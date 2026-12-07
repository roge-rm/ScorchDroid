"""A public list of ScorchDroid servers. Servers register themselves and are
listed once the directory has checked it can reach them."""

from collections import deque
from http import HTTPStatus
from http.client import HTTPConnection
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import ipaddress
import json
import os
import re
import secrets
import shlex
import socket
import subprocess
import sys
from threading import Lock, Thread
import time

MAX_BODY = 8192
MAX_TOTAL = 64          # verified records
MAX_UNVERIFIED = 16     # records still waiting for their check
MAX_PER_ADDRESS = 2
POSTS_PER_MINUTE = 6
EXPIRE_SECONDS = 100
REVERIFY_SECONDS = 600
PROBE_TIMEOUT = 3
CHECK_PATH = "/.well-known/scorchdroid-check"
TEXT_LIMIT = 40
WS_PATH = re.compile(r"/[A-Za-z0-9._~/\-]{0,63}")


def log_reject(ip, reason):
    # One fixed format, matched by the fail2ban filter.
    print(f"reject ip={ip} reason={reason}", file=sys.stderr, flush=True)


def normalize_ip(text):
    """An ipaddress object for text, with IPv4-mapped IPv6 turned into IPv4, or None."""
    try:
        ip = ipaddress.ip_address(text.strip())
    except ValueError:
        return None
    return ip.ipv4_mapped or ip if ip.version == 6 else ip


def source_ip(peer, forwarded):
    """The client address. The last X-Forwarded-For entry (the one the proxy
    added) counts only when the connection comes from this machine."""
    peer_ip = normalize_ip(peer)
    if peer_ip is not None and peer_ip.is_loopback and forwarded:
        last = normalize_ip(forwarded.split(",")[-1])
        if last is not None:
            return last
    return peer_ip


def clean_text(value):
    if not isinstance(value, str):
        return None
    value = "".join(c for c in value if c.isprintable()).strip()
    return value if 0 < len(value) <= TEXT_LIMIT else None

V_TEXT = re.compile(r"[A-Za-z0-9._-]{1,16}")
TEN_YEARS = 10 * 365 * 86400
MAX_TANKS = 64
BIG = 10 ** 9
# Optional game stats: name -> (low, high) for ints.
INT_STATS = {"round": (0, 10000), "rounds": (0, 10000), "turn": (0, 10000), "turns": (0, 10000),
             "humans": (0, 64), "bots": (0, 64), "uptime": (0, TEN_YEARS)}
TEXT_STATS = {"state": 20, "mod": 24, "version": 16}
TANK_INTS = {"team": (0, 4), "score": (-BIG, BIG), "kills": (-BIG, BIG), "wins": (-BIG, BIG)}


def stat_text(value, limit):
    text = clean_text(value)
    return text if text is not None and len(text) <= limit else None


def parse_tank(data):
    if not isinstance(data, dict):
        return None
    tank = {"name": stat_text(data.get("name"), 24)}
    if tank["name"] is None or type(data.get("bot")) is not bool:
        return None
    tank["bot"] = data["bot"]
    for name, (low, high) in TANK_INTS.items():
        value = data.get(name)
        if type(value) is not int or not low <= value <= high:
            return None
        tank[name] = value
    return tank


def parse_stats(data, entry):
    """Adds the optional stats present in data to entry. False if one is invalid."""
    for name, (low, high) in INT_STATS.items():
        if name in data:
            value = data[name]
            if type(value) is not int or not low <= value <= high:
                return False
            entry[name] = value
    for name, limit in TEXT_STATS.items():
        if name in data:
            value = stat_text(data[name], limit)
            if value is None:
                return False
            entry[name] = value
    if "locked" in data:
        if type(data["locked"]) is not bool:
            return False
        entry["locked"] = data["locked"]
    if "tanks" in data:
        tanks = data["tanks"]
        if not isinstance(tanks, list) or len(tanks) > MAX_TANKS:
            return False
        entry["tanks"] = [parse_tank(t) for t in tanks]
        if None in entry["tanks"]:
            return False
    return True


def parse_entry(data):
    """The cleaned fields of a registration, or None if it isn't valid."""
    if not isinstance(data, dict):
        return None
    entry = {"name": clean_text(data.get("name")), "map": clean_text(data.get("map"))}
    if entry["name"] is None or entry["map"] is None:
        return None
    # v is the game's protocol version string, compared as is by clients.
    v = data.get("v")
    if not isinstance(v, str) or not V_TEXT.fullmatch(v):
        return None
    entry["v"] = v
    for name, low, high in (("port", 1, 65535), ("web", 1, 65535),
                            ("slots", 1, 64), ("players", 0, 64)):
        value = data.get(name)
        if type(value) is not int or not low <= value <= high:
            return None
        entry[name] = value
    if entry["players"] > entry["slots"]:
        return None
    ws = data.get("ws", "")
    if ws is None:
        ws = ""
    if not isinstance(ws, str) or (ws and not WS_PATH.fullmatch(ws)):
        return None
    entry["ws"] = ws
    return entry if parse_stats(data, entry) else None


def fetch_check(ip, web):
    """The first 256 bytes of the check file on the server, or None.
    No redirects are followed."""
    conn = HTTPConnection(str(ip), web, timeout=PROBE_TIMEOUT)
    try:
        conn.request("GET", CHECK_PATH, headers={"Host": f"{ip}:{web}"})
        response = conn.getresponse()
        if response.status != 200:
            return None
        return response.read(256)
    except (OSError, ValueError):
        return None
    finally:
        conn.close()


def tcp_connect(ip, port):
    try:
        socket.create_connection((str(ip), port), PROBE_TIMEOUT).close()
        return True
    except OSError:
        return False


def spawn_thread(function):
    Thread(target=function, daemon=True).start()


class Directory(ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, address, state_dir="/srv/scorchdroid", notify="notify-dan",
                 fetch=fetch_check, connect=tcp_connect, spawn=spawn_thread, verify_delay=2.0,
                 clock=time.monotonic, public_only=False):
        super().__init__(address, Handler)
        # Only list public addresses, so the checks never probe the local network.
        self.public_only = public_only
        self.state_dir = state_dir
        self.notify = notify
        self.fetch = fetch
        self.connect = connect
        self.spawn = spawn
        self.verify_delay = verify_delay
        self.clock = clock
        self.lock = Lock()
        self.records = {}      # (ip string, game port) -> record
        self.posts = {}        # address key -> deque of POST times
        self.notified = set()
        self.files = {}        # file name -> (mtime, parsed)

    # Files in the state directory, reread when their mtime changes.
    def watched(self, name, parse):
        path = os.path.join(self.state_dir, name)
        try:
            mtime = os.stat(path).st_mtime_ns
        except OSError:
            self.files.pop(name, None)
            return parse([])
        cached = self.files.get(name)
        if cached is None or cached[0] != mtime:
            try:
                with open(path, encoding="utf-8", errors="replace") as handle:
                    lines = handle.read().splitlines()
            except OSError:
                lines = []
            cached = self.files[name] = (mtime, parse(lines))
        return cached[1]

    def is_banned(self, ip):
        def parse(lines):
            networks = []
            for line in lines:
                line = line.split("#")[0].strip()
                try:
                    networks.append(ipaddress.ip_network(line, strict=False))
                except ValueError:
                    pass
            return networks
        return any(ip.version == net.version and ip in net for net in self.watched("banned", parse))

    def has_blocked_word(self, *texts):
        def parse(lines):
            return [line.strip().casefold() for line in lines if line.strip() and not line.startswith("#")]
        words = self.watched("blocked-words", parse)
        return any(word in text.casefold() for word in words for text in texts)

    def expire(self, now):
        self.records = {key: rec for key, rec in self.records.items() if rec["expires"] > now}
        for key in [k for k, times in self.posts.items() if not times or times[-1] < now - 60]:
            del self.posts[key]

    def rate_limited(self, key, now):
        times = self.posts.setdefault(key, deque())
        while times and times[0] <= now - 60:
            times.popleft()
        if len(times) >= POSTS_PER_MINUTE:
            return True
        times.append(now)
        return False

    def start_verify(self, rec, ip):
        code = secrets.token_urlsafe(24)
        rec["code"] = code
        entry = rec["entry"]
        web, port = entry["web"], entry["port"]
        self.spawn(lambda: self.verify(rec, ip, code, web, port))

    def verify(self, rec, ip, code, web, port):
        """Checks the server serves the code and accepts connections."""
        if self.verify_delay:
            time.sleep(self.verify_delay)
        try:
            served = self.fetch(ip, web)
            ok = served is not None and secrets.compare_digest(served, code.encode()) \
                and self.connect(ip, port)
        except Exception:
            ok = False
        first = False
        with self.lock:
            if rec["code"] != code:
                return
            rec["code"] = None
            key = (str(ip), port)
            verified = sum(1 for r in self.records.values() if r["verified"] and r is not rec)
            if ok and not rec["verified"] and verified >= MAX_TOTAL:
                ok = False
            # A failed check drops the record, so unchecked records can't hold the list.
            if not ok:
                if self.records.get(key) is rec:
                    del self.records[key]
            else:
                rec["verified"] = True
                rec["verified_at"] = self.clock()
                first = str(ip) not in self.notified
                self.notified.add(str(ip))
        if not ok:
            log_reject(ip, "verify")
        elif first:
            self.send_notice(f"ScorchDroid directory: new server {rec['entry']['name']} from {ip}")

    def send_notice(self, message):
        if not self.notify:
            return
        try:
            subprocess.run([*shlex.split(self.notify), message], timeout=10,
                           stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL, check=False)
        except (OSError, subprocess.SubprocessError, ValueError):
            pass

    def listing(self):
        with self.lock:
            self.expire(self.clock())
            rows = [{"host": key[0], **rec["entry"]} for key, rec in self.records.items() if rec["verified"]]
        rows.sort(key=lambda row: (-row["players"], row["name"].casefold()))
        return rows

    def register(self, ip, entry):
        """Handles a valid registration. Returns (status, body, reject reason)."""
        key = (str(ip), entry["port"])
        with self.lock:
            now = self.clock()
            self.expire(now)
            rec = self.records.get(key)
            if rec is None:
                same = sum(1 for k in self.records if k[0] == str(ip))
                if same >= MAX_PER_ADDRESS:
                    return HTTPStatus.TOO_MANY_REQUESTS, None, "limit"
                if sum(1 for r in self.records.values() if not r["verified"]) >= MAX_UNVERIFIED:
                    return HTTPStatus.SERVICE_UNAVAILABLE, None, "busy"
                if sum(1 for r in self.records.values() if r["verified"]) >= MAX_TOTAL:
                    return HTTPStatus.SERVICE_UNAVAILABLE, None, "full"
                rec = self.records[key] = {"verified": False, "verified_at": 0, "code": None}
            elif rec["verified"] and rec["entry"]["web"] != entry["web"]:
                # A new web port needs its own check; the record stays unlisted until it passes.
                rec["verified"] = False
                rec["code"] = None
            rec["entry"] = entry
            rec["expires"] = now + EXPIRE_SECONDS
            if rec["code"] is None and (not rec["verified"] or now - rec["verified_at"] >= REVERIFY_SECONDS):
                self.start_verify(rec, ip)
            if rec["code"] is not None:
                return HTTPStatus.ACCEPTED, {"code": rec["code"]}, None
            return HTTPStatus.NO_CONTENT, None, None


class Handler(BaseHTTPRequestHandler):
    def setup(self):
        super().setup()
        self.connection.settimeout(5)

    def log_message(self, *args):
        pass

    def reply(self, code, data=None):
        body = json.dumps(data, ensure_ascii=False, separators=(",", ":")).encode() if data is not None else b""
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        if body:
            self.wfile.write(body)

    def reject(self, ip, code, reason):
        log_reject(ip, reason)
        self.reply(code)

    def do_OPTIONS(self):
        self.send_response(HTTPStatus.NO_CONTENT)
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, OPTIONS")
        self.send_header("Content-Length", "0")
        self.end_headers()

    def do_GET(self):
        if self.path.split("?")[0] not in ("/servers", "/scorchdroid/servers"):
            self.reply(HTTPStatus.NOT_FOUND)
            return
        self.reply(HTTPStatus.OK, {"servers": self.server.listing()})

    def do_POST(self):
        if self.path.split("?")[0] not in ("/servers", "/scorchdroid/servers"):
            self.reply(HTTPStatus.NOT_FOUND)
            return
        ip = source_ip(self.client_address[0], self.headers.get("X-Forwarded-For", ""))
        if ip is None:
            self.reply(HTTPStatus.BAD_REQUEST)
            return
        server = self.server
        if server.public_only and not ip.is_global:
            self.reject(ip, HTTPStatus.FORBIDDEN, "private")
            return
        if ip.version != 4:
            self.reject(ip, HTTPStatus.FORBIDDEN, "ipv6")
            return
        if server.is_banned(ip):
            self.reject(ip, HTTPStatus.FORBIDDEN, "banned")
            return
        with server.lock:
            limited = server.rate_limited(str(ip), server.clock())
        if limited:
            self.reject(ip, HTTPStatus.TOO_MANY_REQUESTS, "rate")
            return
        try:
            length = int(self.headers.get("Content-Length", ""))
        except ValueError:
            self.reject(ip, HTTPStatus.BAD_REQUEST, "bad")
            return
        if length > MAX_BODY:
            self.close_connection = True
            self.reject(ip, HTTPStatus.REQUEST_ENTITY_TOO_LARGE, "toolarge")
            return
        try:
            entry = parse_entry(json.loads(self.rfile.read(length))) if length > 0 else None
        except (ValueError, OSError, RecursionError):
            entry = None
        if entry is None:
            self.reject(ip, HTTPStatus.BAD_REQUEST, "bad")
            return
        if server.has_blocked_word(entry["name"], entry["map"]):
            self.reject(ip, HTTPStatus.BAD_REQUEST, "blocked")
            return
        # The operator doesn't choose player names, so a blocked one is replaced.
        for tank in entry.get("tanks", ()):
            if server.has_blocked_word(tank["name"]):
                tank["name"] = "Player"
        status, body, reason = server.register(ip, entry)
        if reason:
            self.reject(ip, status, reason)
        else:
            self.reply(status, body)


def main():
    address = (os.environ.get("SCORCHDROID_DIRECTORY_BIND", "127.0.0.1"),
               int(os.environ.get("SCORCHDROID_DIRECTORY_PORT", "27305")))
    state_dir = os.environ.get("SCORCHDROID_DIRECTORY_STATE_DIR", "/srv/scorchdroid")
    notify = os.environ.get("SCORCHDROID_DIRECTORY_NOTIFY", "notify-dan")
    public_only = os.environ.get("SCORCHDROID_DIRECTORY_ALLOW_PRIVATE", "") != "1"
    with Directory(address, state_dir, notify, public_only=public_only) as directory:
        directory.serve_forever()


if __name__ == "__main__":
    main()

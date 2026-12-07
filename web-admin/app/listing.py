"""Registers the server with the public directory (server-directory/).

The directory answers the first POST with a one-time code. It then fetches
that code from /.well-known/scorchdroid-check on the web port and connects
to the game port, and lists the server if both work. Nothing here needs
fastapi: main.py only serves `lister.code` and shows `lister.state_text()`.
"""

import http.client
import json
import logging
import os
import re
import socket
import time
import urllib.parse

LOG = logging.getLogger("scorchdroid.listing")

DEFAULT_URL = "https://play.hunke.ws/scorchdroid/servers"
INTERVAL = 30
TIMEOUT = 5
# Posts in a row that ask for a code before we say the directory could not
# reach us (the directory starts the check again on every post).
WAITING_LIMIT = 4
TEXT_LIMIT = 40
# After a 400 or 403 the directory would refuse the same entry again.
REFUSED_PAUSE = 600
CODE = re.compile(r"[A-Za-z0-9_-]{1,64}")


def clean(value, fallback, limit=TEXT_LIMIT):
    """Printable characters only, trimmed and cut to what the directory accepts."""
    value = "".join(c for c in str(value or "") if c.isprintable()).strip()[:limit].strip()
    return value or fallback


def number(value, low, high):
    """value as an int held within low..high; anything that isn't a number is low."""
    try:
        return max(low, min(high, int(value)))
    except (TypeError, ValueError, OverflowError):
        return low


class V4Mixin:
    """Connects over IPv4 only, since the game sockets are IPv4 only. TLS still
    checks the host name."""

    def connect(self):
        family, kind, proto, _, address = socket.getaddrinfo(
            self.host, self.port, socket.AF_INET, socket.SOCK_STREAM)[0]
        sock = socket.socket(family, kind, proto)
        try:
            sock.settimeout(self.timeout)
            sock.connect(address)
            self.sock = self.wrap(sock)
        except BaseException:
            sock.close()
            raise

    def wrap(self, sock):
        return sock


class V4HTTPConnection(V4Mixin, http.client.HTTPConnection):
    pass


class V4HTTPSConnection(V4Mixin, http.client.HTTPSConnection):
    def wrap(self, sock):
        return self._context.wrap_socket(sock, server_hostname=self.host)


def send(url, body, timeout):
    """POSTs JSON over IPv4. Returns (status, body bytes)."""
    parts = urllib.parse.urlsplit(url)
    if parts.scheme not in ("http", "https"):
        raise ValueError("the directory URL must be http or https")
    cls = V4HTTPSConnection if parts.scheme == "https" else V4HTTPConnection
    conn = cls(parts.hostname, parts.port, timeout=timeout)
    try:
        path = parts.path or "/"
        if parts.query:
            path += "?" + parts.query
        conn.request("POST", path, body, {"Content-Type": "application/json"})
        response = conn.getresponse()
        return response.status, response.read(4096)
    finally:
        conn.close()

class Lister:
    def __init__(self, enabled=None, url=None, game_port=None, web_port=None, ws="/play/ws",
                 clock=time.monotonic):
        env = os.environ
        self.enabled = env.get("PUBLIC_LISTING", "0") == "1" if enabled is None else enabled
        self.url = url or env.get("DIRECTORY_URL") or DEFAULT_URL
        self.game_port = int(game_port or env.get("PUBLIC_GAME_PORT") or env.get("GAME_PORT") or 27270)
        self.web_port = int(web_port or env.get("PUBLIC_WEB_PORT") or env.get("WEB_PORT") or 8080)
        self.ws = ws
        self.clock = clock
        self._paused_until = 0
        self.code = None
        self.state = "off" if not self.enabled else "waiting"
        self.reason = ""
        self._waiting = 0
        self._failed_before = set()
        self._ok_logged = False

    def state_text(self):
        if self.state == "failed":
            return f"failed: {self.reason}"
        return {"off": "off", "waiting": "waiting for check", "listed": "listed"}[self.state]

    def entry(self, status):
        slots = max(1, int(status.get("maxPlayers") or 1))
        players = int(status.get("humans") or 0) + int(status.get("bots") or 0)
        entry = {
            "name": clean(status.get("serverName"), "ScorchDroid"),
            # The directory refuses an empty map, so a server between games says "unknown".
            "map": clean(status.get("landscape"), "unknown"),
            "players": max(0, min(players, slots)),
            "slots": slots,
            "port": self.game_port,
            "web": self.web_port,
            "ws": self.ws,
            "v": str(status.get("protocolVersion") or ""),
        }
        entry.update(self.stats(status))
        return entry

    @staticmethod
    def stats(status):
        """The optional game stats, cut to the directory's limits."""
        out = {
            "state": clean(status.get("stateName"), "unknown", 20),
            "mod": clean(status.get("mod"), "unknown", 24),
            "version": clean(status.get("gameVersion"), "unknown", 16),
            "locked": bool(status.get("locked")),
            "uptime": number(status.get("uptime"), 0, 10 * 365 * 86400),
        }
        for key in ("round", "rounds", "turn", "turns"):
            out[key] = number(status.get(key), 0, 10000)
        for key in ("humans", "bots"):
            out[key] = number(status.get(key), 0, 64)
        tanks = status.get("tanks")
        out["tanks"] = [{
            "name": clean(tank.get("name"), "Player", 24),
            "bot": bool(tank.get("bot")),
            "team": number(tank.get("team"), 0, 4),
            "score": number(tank.get("score"), -10 ** 9, 10 ** 9),
            "kills": number(tank.get("kills"), -10 ** 9, 10 ** 9),
            "wins": number(tank.get("wins"), -10 ** 9, 10 ** 9),
        } for tank in (tanks if isinstance(tanks, list) else [])[:64] if isinstance(tank, dict)]
        return out

    def post(self, status):
        """Sends one registration. Blocking; call it from a worker thread."""
        if not self.enabled or not status.get("running"):
            return
        if self.clock() < self._paused_until:
            return
        body = json.dumps(self.entry(status)).encode()
        try:
            code, data = send(self.url, body, TIMEOUT)
        except Exception as error:
            self._fail(f"{type(error).__name__}: {error}")
            return
        if code in (400, 403):
            self._paused_until = self.clock() + REFUSED_PAUSE
            self._fail(f"the directory answered {code}")
            return
        if code == 202:
            try:
                code_text = json.loads(data)["code"]
                if not isinstance(code_text, str) or not CODE.fullmatch(code_text):
                    raise ValueError
            except (ValueError, KeyError, TypeError):
                self._fail("the directory sent no code")
                return
            self.code = code_text
            self._waiting += 1
            if self._waiting >= WAITING_LIMIT:
                self._fail("the directory could not reach the game port or the web port")
            else:
                self.state, self.reason = "waiting", ""
            return
        if code == 204:
            self._waiting = 0
            self.state, self.reason = "listed", ""
            self._failed_before.clear()
            if not self._ok_logged:
                self._ok_logged = True
                LOG.info("listed in the public directory %s", self.url)
            return
        self._fail(f"the directory answered {code}")

    def _fail(self, reason):
        self.state, self.reason = "failed", reason
        self._ok_logged = False
        kind = reason.split(":")[0]
        if kind not in self._failed_before:
            self._failed_before.add(kind)
            LOG.warning("public listing failed: %s", reason)

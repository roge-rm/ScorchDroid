import http.client
import json
import os
import tempfile
from http.server import BaseHTTPRequestHandler, HTTPServer
from threading import Thread
import unittest
from unittest import mock

import directory


class Harness(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.now = 1000.0
        self.pending = []
        self.served = {}        # ip string -> code the fake server serves
        self.reachable = True
        self.notices = []
        self.rejects = []
        self.fetches = []
        patcher = mock.patch.object(directory, "log_reject", lambda ip, reason: self.rejects.append((str(ip), reason)))
        patcher.start()
        self.addCleanup(patcher.stop)
        self.dir = directory.Directory(("127.0.0.1", 0), self.tmp.name, "", self.fetch, self.connect,
                                       self.pending.append, 0, lambda: self.now)
        self.dir.send_notice = self.notices.append
        self.thread = Thread(target=self.dir.serve_forever, daemon=True)
        self.thread.start()
        self.addCleanup(self.stop)

    def stop(self):
        self.dir.shutdown()
        self.dir.server_close()

    def fetch(self, ip, web):
        self.fetches.append((str(ip), web))
        code = self.served.get(str(ip))
        return code.encode() if code is not None else None

    def connect(self, ip, port):
        return self.reachable

    def run_verifies(self):
        while self.pending:
            self.pending.pop(0)()

    def request(self, method, path="/servers", body=None, ip="1.2.3.4", raw=None, headers=None):
        conn = http.client.HTTPConnection("127.0.0.1", self.dir.server_address[1], timeout=5)
        head = {"X-Forwarded-For": ip} if ip else {}
        head.update(headers or {})
        data = raw if raw is not None else (json.dumps(body).encode() if body is not None else None)
        conn.request(method, path, data, head)
        response = conn.getresponse()
        text = response.read()
        conn.close()
        return response.status, (json.loads(text) if text else None)

    def entry(self, **changes):
        base = {"name": "Test", "map": "Sea", "players": 1, "slots": 8, "port": 27270, "web": 8080,
                "ws": "/ws", "v": "ew"}
        base.update(changes)
        return base

    def post(self, ip="1.2.3.4", **changes):
        return self.request("POST", body=self.entry(**changes), ip=ip)

    def run_verifies_with_codes(self):
        for rec in self.dir.records.values():
            if rec["code"]:
                self.served[self.ip_of(rec)] = rec["code"]
        self.run_verifies()

    def ip_of(self, rec):
        return next(k[0] for k, r in self.dir.records.items() if r is rec)

    def list(self):
        return self.request("GET")[1]["servers"]

    def register(self, ip="1.2.3.4", **changes):
        status, body = self.post(ip, **changes)
        self.assertEqual(status, 202)
        self.served[ip] = body["code"]
        self.run_verifies()
        return body["code"]


class VerifyTests(Harness):
    def test_private_addresses_rejected_when_public_only(self):
        self.dir.public_only = True
        for ip in ("10.0.0.5", "192.168.1.2", "127.0.0.1", "fd00::1"):
            self.assertEqual(self.post(ip)[0], 403)
        self.assertEqual(self.post("1.2.3.4")[0], 202)

    def test_first_post_gets_code_and_is_not_listed(self):
        status, body = self.post()
        self.assertEqual(status, 202)
        self.assertTrue(body["code"])
        self.assertEqual(self.list(), [])

    def test_verified_then_listed_with_source_ip(self):
        self.register()
        self.assertEqual(self.post()[0], 204)
        rows = self.list()
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0], {"host": "1.2.3.4", "name": "Test", "map": "Sea", "players": 1,
                                   "slots": 8, "port": 27270, "web": 8080, "ws": "/ws", "v": "ew"})
        self.assertEqual(self.fetches, [("1.2.3.4", 8080)])
        self.assertEqual(len(self.notices), 1)

    def test_wrong_code_not_listed_and_retries(self):
        status, body = self.post()
        self.served["1.2.3.4"] = "nope"
        self.run_verifies()
        self.assertEqual(self.list(), [])
        self.assertIn(("1.2.3.4", "verify"), self.rejects)
        status, body = self.post()
        self.assertEqual(status, 202)
        self.served["1.2.3.4"] = body["code"]
        self.run_verifies()
        self.assertEqual(len(self.list()), 1)

    def test_unreachable_game_port_not_listed(self):
        self.reachable = False
        self.register()
        self.assertEqual(self.list(), [])

    def test_pending_code_repeated(self):
        first = self.post()[1]["code"]
        self.assertEqual(self.post()[1]["code"], first)

    def test_reverify_after_ten_minutes_with_new_code(self):
        code = self.register()
        for _ in range(6):
            self.now += 90
            self.assertEqual(self.post()[0], 204)
        self.now += 90
        status, body = self.post()
        self.assertEqual(status, 202)
        self.assertNotEqual(body["code"], code)
        self.assertEqual(len(self.list()), 1)
        self.run_verifies()          # server still serves the old code
        self.assertEqual(self.list(), [])

    def test_notify_once_per_address(self):
        self.register(port=1111)
        self.now += 700
        self.register(port=1111)
        self.assertEqual(len(self.notices), 1)

class LimitTests(Harness):
    def test_two_per_address(self):
        self.post(port=1)
        self.post(port=2)
        self.assertEqual(self.post(port=3)[0], 429)
        self.assertIn(("1.2.3.4", "limit"), self.rejects)

    def test_unverified_cap_is_separate(self):
        for i in range(directory.MAX_UNVERIFIED):
            self.assertEqual(self.post(f"10.0.0.{i + 1}")[0], 202)
        self.assertEqual(self.post("9.9.9.9")[0], 503)
        self.assertIn(("9.9.9.9", "busy"), self.rejects)
        # Existing records can still be posted again.
        self.assertEqual(self.post("10.0.0.1")[0], 202)
        # Verified records don't use the unverified room.
        self.run_verifies_with_codes()
        self.assertEqual(self.post("9.9.9.9")[0], 202)

    def test_verified_total_limit(self):
        for i in range(directory.MAX_TOTAL):
            self.dir.records[(f"10.1.{i}.1", 1)] = {"verified": True, "verified_at": 1000.0, "code": None,
                                                   "expires": 1e9, "entry": self.entry()}
        self.assertEqual(self.post("9.9.9.9")[0], 503)
        self.assertIn(("9.9.9.9", "full"), self.rejects)

    def test_failed_check_removes_record(self):
        self.assertEqual(self.post()[0], 202)
        self.run_verifies()
        self.assertEqual(self.dir.records, {})
        self.register()
        self.assertEqual(len(self.list()), 1)
        self.now += 700
        self.assertEqual(self.post()[0], 202)
        self.served.clear()
        self.run_verifies()
        self.assertEqual(self.dir.records, {})
        self.assertEqual(self.list(), [])

    def test_ipv6_refused(self):
        self.assertEqual(self.post("2001:db8::1")[0], 403)
        self.assertIn(("2001:db8::1", "ipv6"), self.rejects)
        self.assertEqual(self.dir.records, {})

    def test_web_port_change_needs_a_new_check(self):
        self.register()
        self.assertEqual(self.post()[0], 204)
        status, body = self.post(web=9090)
        self.assertEqual(status, 202)
        self.assertEqual(self.list(), [])
        self.served["1.2.3.4"] = body["code"]
        self.run_verifies()
        self.assertEqual(self.fetches[-1], ("1.2.3.4", 9090))
        self.assertEqual(self.list()[0]["web"], 9090)

    def test_rate_limit(self):
        for _ in range(6):
            self.post()
        self.assertEqual(self.post()[0], 429)
        self.assertIn(("1.2.3.4", "rate"), self.rejects)
        self.now += 61
        self.assertEqual(self.post()[0], 202)

    def test_body_too_large(self):
        status, _ = self.request("POST", raw=b"{" + b" " * 9000 + b"}")
        self.assertEqual(status, 413)
        self.assertIn(("1.2.3.4", "toolarge"), self.rejects)

    def test_expiry(self):
        self.register()
        self.post()
        self.assertEqual(len(self.list()), 1)
        self.now += 101
        self.assertEqual(self.list(), [])


class TextTests(Harness):
    def test_controls_stripped(self):
        self.register(name="Hi\x00\x07 there\n")
        self.assertEqual(self.list()[0]["name"], "Hi there")

    def test_bad_fields(self):
        for changes in ({"name": ""}, {"name": "x" * 41}, {"map": 5}, {"players": 9}, {"port": 0},
                        {"web": "80"}, {"ws": "http://x"}, {"v": 3}, {"v": "a b"}, {"slots": 0}):
            self.now += 20
            self.assertEqual(self.post(**changes)[0], 400, changes)
        self.now += 60
        self.assertEqual(self.request("POST", raw=b"not json")[0], 400)
        self.assertEqual(self.request("POST", raw=b"[]")[0], 400)

    def test_blocked_words(self):
        with open(os.path.join(self.tmp.name, "blocked-words"), "w") as f:
            f.write("# words\nBadword\n")
        self.assertEqual(self.post(name="a BADWORD b")[0], 400)
        self.assertIn(("1.2.3.4", "blocked"), self.rejects)
        self.assertEqual(self.post(name="fine")[0], 202)

    def test_sorted(self):
        self.register("1.1.1.1", name="beta", players=2)
        self.register("1.1.1.2", name="Alpha", players=2)
        self.register("1.1.1.3", name="zed", players=5)
        self.assertEqual([r["name"] for r in self.list()], ["zed", "Alpha", "beta"])


class StatsTests(Harness):
    TANK = {"name": "Ann", "bot": False, "team": 1, "score": 5, "kills": 2, "wins": 1}

    def post(self, ip="1.2.3.4", **changes):
        self.dir.posts.clear()
        return super().post(ip, **changes)

    def listed_row(self, **changes):
        self.assertEqual(self.post(**changes)[0], 202)
        self.dir.records[("1.2.3.4", 27270)]["verified"] = True
        return self.list()[0]

    def test_valid_stats_are_listed(self):
        stats = {"state": "Playing", "round": 2, "rounds": 10, "turn": 3, "turns": 5, "mod": "apoc",
                 "version": "42.1", "humans": 1, "bots": 2, "uptime": 99, "locked": True,
                 "tanks": [self.TANK]}
        row = self.listed_row(**stats)
        for key, value in stats.items():
            self.assertEqual(row[key], value)

    def test_missing_stats_are_fine(self):
        row = self.listed_row()
        for key in ("state", "round", "tanks", "locked", "uptime"):
            self.assertNotIn(key, row)

    def test_wrong_type_or_range_is_bad(self):
        bad = [("state", 5), ("state", "x" * 21), ("state", ""), ("mod", "m" * 25), ("version", "v" * 17),
               ("round", "1"), ("round", True), ("round", 1.5), ("round", -1), ("round", 10001),
               ("rounds", 10001), ("turn", -1), ("turns", 10001), ("humans", 65), ("bots", -1),
               ("uptime", -1), ("uptime", 10 * 365 * 86400 + 1), ("locked", 1), ("locked", "yes"),
               ("tanks", "x"), ("tanks", [1]), ("tanks", [dict(self.TANK, name="n" * 25)]),
               ("tanks", [dict(self.TANK, name=5)]), ("tanks", [dict(self.TANK, bot=0)]),
               ("tanks", [dict(self.TANK, team=5)]), ("tanks", [dict(self.TANK, team=-1)]),
               ("tanks", [dict(self.TANK, score=10 ** 9 + 1)]), ("tanks", [dict(self.TANK, kills="1")]),
               ("tanks", [{k: v for k, v in self.TANK.items() if k != "wins"}])]
        for key, value in bad:
            with self.subTest(key=key, value=value):
                self.assertEqual(self.post(**{key: value})[0], 400)

    def test_limits_are_accepted(self):
        tank = dict(self.TANK, name="n" * 24, team=4, score=-10 ** 9, kills=10 ** 9)
        row = self.listed_row(state="s" * 20, mod="m" * 24, version="v" * 16, round=10000, humans=64,
                              uptime=10 * 365 * 86400, tanks=[tank] * 64)
        self.assertEqual(len(row["tanks"]), 64)

    def test_too_many_tanks(self):
        self.assertEqual(self.post(tanks=[self.TANK] * 65)[0], 400)

    def test_blocked_tank_name_is_replaced(self):
        with open(os.path.join(self.tmp.name, "blocked-words"), "w") as f:
            f.write("badword\n")
        row = self.listed_row(tanks=[dict(self.TANK, name="xBADWORDx"), self.TANK])
        self.assertEqual([t["name"] for t in row["tanks"]], ["Player", "Ann"])


class BanTests(Harness):
    def ban(self, text):
        path = os.path.join(self.tmp.name, "banned")
        with open(path, "w") as f:
            f.write(text)
        st = os.stat(path)
        os.utime(path, ns=(st.st_atime_ns, st.st_mtime_ns + 5_000_000_000))

    def test_ban_file_and_reread(self):
        self.assertEqual(self.post()[0], 202)
        self.ban("# comment\n1.2.3.0/24\n")
        self.assertEqual(self.post()[0], 403)
        self.assertIn(("1.2.3.4", "banned"), self.rejects)
        self.assertEqual(self.post("5.6.7.8")[0], 202)
        self.ban("")
        self.assertEqual(self.post()[0], 202)


class SourceTests(unittest.TestCase):
    def test_source_ip(self):
        f = lambda peer, xff: str(directory.source_ip(peer, xff))
        self.assertEqual(f("127.0.0.1", "9.9.9.9, 8.8.8.8"), "8.8.8.8")
        self.assertEqual(f("::1", "7.7.7.7"), "7.7.7.7")
        self.assertEqual(f("203.0.113.5", "8.8.8.8"), "203.0.113.5")
        self.assertEqual(f("127.0.0.1", "garbage"), "127.0.0.1")
        self.assertEqual(f("127.0.0.1", ""), "127.0.0.1")
        self.assertEqual(f("::ffff:127.0.0.1", "1.2.3.4"), "1.2.3.4")


class RealProbeTests(unittest.TestCase):
    def serve(self, handler):
        server = HTTPServer(("127.0.0.1", 0), handler)
        Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        return server.server_address[1]

    def test_real_check(self):
        class Check(BaseHTTPRequestHandler):
            def do_GET(self):
                if self.path == directory.CHECK_PATH:
                    self.send_response(200)
                    self.end_headers()
                    self.wfile.write(b"secret" + b"x" * 1000)
                else:
                    self.send_response(404)
                    self.end_headers()

            def log_message(self, *args):
                pass

        port = self.serve(Check)
        ip = directory.normalize_ip("127.0.0.1")
        got = directory.fetch_check(ip, port)
        self.assertEqual(len(got), 256)
        self.assertTrue(got.startswith(b"secret"))
        self.assertTrue(directory.tcp_connect(ip, port))
        self.assertIsNone(directory.fetch_check(ip, 1))
        self.assertFalse(directory.tcp_connect(ip, 1))

    def test_redirect_not_followed(self):
        class Redirect(BaseHTTPRequestHandler):
            def do_GET(self):
                self.send_response(302)
                self.send_header("Location", "/other")
                self.end_headers()

            def log_message(self, *args):
                pass

        port = self.serve(Redirect)
        self.assertIsNone(directory.fetch_check(directory.normalize_ip("127.0.0.1"), port))


if __name__ == "__main__":
    unittest.main()

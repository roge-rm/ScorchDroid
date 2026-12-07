"""Runs the real directory (server-directory/directory.py) against the Lister."""

import http.client
import json
import os
import socket
import sys
import tempfile
import time
import unittest
from http.server import BaseHTTPRequestHandler, HTTPServer
from threading import Thread

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "server-directory"))

import directory  # noqa: E402
from app import listing  # noqa: E402
from app.listing import Lister  # noqa: E402

STATUS = {"running": True, "serverName": "Test Server", "landscape": "Island",
          "humans": 1, "bots": 2, "maxPlayers": 8, "protocolVersion": "ew"}


class CheckServer(HTTPServer):
    """Stands in for the web port: serves the lister's code like main.py does."""

    def __init__(self, lister):
        super().__init__(("127.0.0.1", 0), self.handler(lister))

    @staticmethod
    def handler(lister):
        class Handler(BaseHTTPRequestHandler):
            def do_GET(self):
                if self.path != "/.well-known/scorchdroid-check" or not lister.code:
                    self.send_response(404)
                    self.end_headers()
                    return
                body = lister.code.encode()
                self.send_response(200)
                self.send_header("Content-Type", "text/plain")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, *args):
                pass
        return Handler


class ListingTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = directory.Directory(("127.0.0.1", 0), tmp.name, "", verify_delay=0.1, public_only=False)
        Thread(target=self.dir.serve_forever, daemon=True).start()
        self.addCleanup(lambda: (self.dir.shutdown(), self.dir.server_close()))
        # A listening socket for the game port check.
        self.game = socket.socket()
        self.game.bind(("127.0.0.1", 0))
        self.game.listen(5)
        self.addCleanup(self.game.close)
        self.url = f"http://127.0.0.1:{self.dir.server_address[1]}/servers"

    def lister(self, serve_code=True):
        lister = Lister(enabled=True, url=self.url, game_port=self.game.getsockname()[1], web_port=1)
        if serve_code:
            web = CheckServer(lister)
            Thread(target=web.serve_forever, daemon=True).start()
            self.addCleanup(lambda: (web.shutdown(), web.server_close()))
            lister.web_port = web.server_address[1]
        return lister

    def listed(self):
        conn = http.client.HTTPConnection("127.0.0.1", self.dir.server_address[1], timeout=5)
        conn.request("GET", "/servers")
        data = json.loads(conn.getresponse().read())
        conn.close()
        return data["servers"]

    def wait_for(self, condition):
        end = time.time() + 5
        while time.time() < end:
            if condition():
                return True
            time.sleep(0.05)
        return False

    def test_register_verify_list(self):
        lister = self.lister()
        self.assertEqual(lister.state_text(), "waiting for check")
        lister.post(STATUS)
        self.assertIsNotNone(lister.code)
        self.assertEqual(lister.state_text(), "waiting for check")
        self.assertTrue(self.wait_for(lambda: self.listed()))
        lister.post(STATUS)
        self.assertEqual(lister.state_text(), "listed")
        row = self.listed()[0]
        self.assertEqual((row["name"], row["map"], row["players"], row["slots"], row["v"]),
                         ("Test Server", "Island", 3, 8, "ew"))
        self.assertEqual(row["ws"], "/play/ws")

    def test_full_status_is_listed(self):
        lister = self.lister()
        status = dict(STATUS, stateName="Playing", round=2, rounds=10, turn=3, turns=5, mod="apoc",
                      gameVersion="43.2", uptime=99, locked=True,
                      tanks=[{"name": "Ann", "bot": False, "team": 1, "score": 5, "kills": 2, "wins": 1,
                              "money": 100},
                             {"name": "B" * 40, "bot": True, "team": 0, "score": -3, "kills": 0, "wins": 0}] * 40)
        lister.post(status)
        self.assertTrue(self.wait_for(lambda: self.listed()))
        lister.post(status)
        self.assertEqual(lister.state_text(), "listed")
        row = self.listed()[0]
        self.assertEqual((row["state"], row["round"], row["rounds"], row["turn"], row["turns"]),
                         ("Playing", 2, 10, 3, 5))
        self.assertEqual((row["mod"], row["version"], row["humans"], row["bots"], row["uptime"], row["locked"]),
                         ("apoc", "43.2", 1, 2, 99, True))
        self.assertEqual(len(row["tanks"]), 64)
        self.assertEqual(row["tanks"][0], {"name": "Ann", "bot": False, "team": 1, "score": 5, "kills": 2, "wins": 1})
        self.assertEqual(row["tanks"][1]["name"], "B" * 24)

    def test_failed_check_is_reported(self):
        lister = self.lister(serve_code=False)
        for _ in range(4):
            lister.post(STATUS)
            time.sleep(0.4)
        self.assertEqual(self.listed(), [])
        self.assertTrue(lister.state_text().startswith("failed: "), lister.state_text())

    def test_rejected_and_unreachable(self):
        lister = self.lister()
        lister.post(dict(STATUS, protocolVersion=""))
        self.assertEqual(lister.state_text(), "failed: the directory answered 400")
        lister = self.lister()
        lister.url = "http://127.0.0.1:1/servers"
        lister.post(STATUS)
        self.assertTrue(lister.state_text().startswith("failed: "))

    def test_long_name_is_trimmed_and_listed(self):
        lister = self.lister()
        status = dict(STATUS, serverName="  " + "N" * 60 + "\x07  ", landscape="Is\x01land " + "m" * 60)
        entry = lister.entry(status)
        self.assertEqual(entry["name"], "N" * 40)
        self.assertEqual(len(entry["map"]), 40)
        self.assertTrue(entry["map"].startswith("Island"))
        self.assertEqual(lister.entry(dict(STATUS, landscape="\x01"))["map"], "unknown")
        lister.post(status)
        self.assertIsNotNone(lister.code)
        self.assertTrue(self.wait_for(lambda: self.listed()))
        self.assertEqual(self.listed()[0]["name"], "N" * 40)

    def test_refusal_pauses_posting_for_ten_minutes(self):
        now = [100.0]
        lister = self.lister()
        lister.clock = lambda: now[0]
        lister.post(dict(STATUS, maxPlayers=0, serverName="", protocolVersion=""))
        self.assertEqual(lister.state_text(), "failed: the directory answered 400")
        posts = []
        original = listing.send
        listing.send = lambda *a: (posts.append(a), original(*a))[1]
        self.addCleanup(lambda: setattr(listing, "send", original))
        now[0] += 599
        lister.post(STATUS)
        self.assertEqual(posts, [])
        self.assertEqual(lister.state_text(), "failed: the directory answered 400")
        now[0] += 2
        lister.post(STATUS)
        self.assertEqual(len(posts), 1)
        self.assertEqual(lister.state_text(), "waiting for check")

    def test_recheck_shows_after_listed(self):
        lister = self.lister()
        lister.post(STATUS)
        self.assertTrue(self.wait_for(lambda: self.listed()))
        lister.post(STATUS)
        self.assertEqual(lister.state_text(), "listed")
        self.dir.records[next(iter(self.dir.records))]["verified_at"] = -1e9
        lister.post(STATUS)
        self.assertEqual(lister.state_text(), "waiting for check")

    def test_bad_code_is_a_failure(self):
        for code in ("a b", "x" * 65, 5, "", "../x"):
            reply = json.dumps({"code": code}).encode()

            class Handler(BaseHTTPRequestHandler):
                def do_POST(self):
                    self.rfile.read(int(self.headers["Content-Length"]))
                    self.send_response(202)
                    self.send_header("Content-Length", str(len(reply)))
                    self.end_headers()
                    self.wfile.write(reply)

                def log_message(self, *args):
                    pass
            server = HTTPServer(("127.0.0.1", 0), Handler)
            Thread(target=server.serve_forever, daemon=True).start()
            lister = Lister(enabled=True, url=f"http://127.0.0.1:{server.server_address[1]}/servers")
            lister.post(STATUS)
            server.shutdown()
            server.server_close()
            self.assertIsNone(lister.code, code)
            self.assertEqual(lister.state_text(), "failed: the directory sent no code", code)

    def test_off_does_nothing(self):
        lister = Lister(enabled=False, url=self.url)
        lister.post(STATUS)
        self.assertEqual((lister.state_text(), lister.code), ("off", None))
        self.assertEqual(self.listed(), [])



@unittest.skipUnless(__import__("importlib").util.find_spec("fastapi"), "fastapi not installed")
class RouteTest(unittest.TestCase):
    def test_check_route_is_open(self):
        os.environ["ADMIN_PASSWORD"] = "x"
        from fastapi.testclient import TestClient
        from app import main
        client = TestClient(main.app)
        main.lister.code = None
        self.assertEqual(client.get("/.well-known/scorchdroid-check").status_code, 404)
        main.lister.code = "abc"
        reply = client.get("/.well-known/scorchdroid-check")
        self.assertEqual((reply.status_code, reply.text), (200, "abc"))
        self.assertTrue(reply.headers["content-type"].startswith("text/plain"))


if __name__ == "__main__":
    unittest.main()

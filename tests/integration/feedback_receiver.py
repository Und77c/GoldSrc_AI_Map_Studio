import http.client
import json
from pathlib import Path
import sqlite3
import sys
import threading
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "services/feedback"))
import receiver


class Inbox(unittest.TestCase):
    def setUp(self):
        self.db = sqlite3.connect(":memory:", check_same_thread=False)
        self.app = receiver.Server(self.db, 0)
        self.addCleanup(self.db.close)
        self.addCleanup(self.app.server_close)
        self.report = dict(build="0.1.0-beta.18 x64", kind="bug", description="Synthetic test")

    def send(self, data, region="CN", path=receiver.PATH):
        thread = threading.Thread(target=self.app.handle_request)
        thread.start()
        conn = http.client.HTTPConnection(*self.app.server_address, timeout=3)
        conn.request("POST", path, data, {"X-GAMS-Region": region, "Content-Type": "application/json"})
        status = conn.getresponse().status
        conn.close()
        thread.join()
        return status

    def test_routes(self):
        data = json.dumps(self.report)
        for region in ["", "US", "cn"]:
            self.assertEqual(self.send(data, region), 400)
        self.assertEqual(self.send(data, path=receiver.PATH+"?id=1"), 400)
        self.assertEqual(self.send(data), 201)
        stored = self.db.execute("SELECT * FROM reports").fetchall()
        self.assertEqual(len(stored), 1)
        self.assertEqual(json.loads(stored[0][1]), self.report)

    def test_rejects(self):
        for extra in [dict(user="someone"), dict(ip="1.2.3.4"), dict(device={"serial": "abc"}),
                      dict(exit="unclean"), dict(description="a@b.org"), dict(description="a.map"),
                      dict(description="C:\\Users\\test"), dict(description="1.2.3.4"),
                      dict(description="12345678901"), dict(description="x"*241)]:
            self.assertEqual(self.send(json.dumps(dict(self.report, **extra))), 400)
        for raw in [b"\xff", b"[]", b'{"a":0,"a":1}', b"["*2000, b"x"*4097]:
            self.assertEqual(self.send(raw), 400)

    def test_incident_device_and_expiry(self):
        device = dict(os="Windows 11", cpu="Example CPU @ 3.0GHz", gpu="Example GPU", threads=8,
                      scale=100, screen="1920x1080", hz=60, renderer="ready", vulkan="1.2.3",
                      ramGiB=16, driver=12345)
        self.report.update(kind="interruption", previousBuild="0.1.0-beta.17 x86", exit="0xc0000005",
                           description="", device=device)
        self.assertEqual(self.send(json.dumps(self.report)), 201)
        device["uuid"] = "no"
        self.assertEqual(self.send(json.dumps(self.report)), 400)
        self.db.execute("UPDATE reports SET received=1")
        self.app.next_cleanup = 0
        self.app.service_actions()
        self.assertEqual(self.db.execute("SELECT COUNT(*) FROM reports").fetchone()[0], 0)


if __name__ == "__main__":
    unittest.main()

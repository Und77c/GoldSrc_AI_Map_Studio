"""Local-only, write-only GAMS feedback receiver behind nginx. Python 3.6+."""
import json
import os
import re
import sqlite3
import time
from http.server import BaseHTTPRequestHandler, HTTPServer

DB = "/var/lib/gams-feedback/reports.sqlite3"
PATH = "/gams/feedback/v1"
LIMIT = 4096
MAX_REPORTS = 10000
AGE = 30 * 86400
VERSION = r"[0-9]+\.[0-9]+\.[0-9]+(?:-[a-zA-Z0-9.]+)?"
PRIVATE = re.compile(r"[@\\/]|[0-9]{7}|(?:[0-9]{1,3}\.){3}[0-9]{1,3}|"
                     r"\.(?:map|rmf|jmf|vmf|bsp|wad)\b|https?:|password|token|密码|密钥", re.I)


def matches(value, pattern):
    return isinstance(value, str) and len(value) <= 128 and re.fullmatch(pattern, value)


def valid_device(d):
    if not isinstance(d, dict) or set(d) != {
        "os", "cpu", "threads", "ramGiB", "screen", "scale", "hz",
        "gpu", "vulkan", "driver", "renderer"
    }:
        return False
    for key in ("os", "cpu", "gpu"):
        if not matches(d[key], r"[a-zA-Z0-9 ()._+@-]{1,128}"):
            return False
    for key, limit in (("threads", 4096), ("ramGiB", 65536), ("scale", 2000),
                       ("hz", 4000), ("driver", 4294967295)):
        if type(d[key]) is not int or not 0 <= d[key] <= limit:
            return False
    return (matches(d["screen"], r"[0-9]{1,6}x[0-9]{1,6}") and
            matches(d["vulkan"], r"[0-9]{1,3}\.[0-9]{1,4}\.[0-9]{1,4}") and
            d["renderer"] in ("ready", "failed", "unknown"))


def valid(d):
    if not isinstance(d, dict) or set(d) - {"build", "kind", "description", "device", "exit", "previousBuild"}:
        return False
    if not matches(d.get("build"), VERSION + r" x(?:64|86)"):
        return False
    if "device" in d and not valid_device(d["device"]):
        return False
    text = d.get("description")
    if not isinstance(text, str) or len(text) > 240 or PRIVATE.search(text):
        return False
    if any(not c.isprintable() and c != "\n" for c in text):
        return False
    if d.get("kind") == "interruption":
        return (matches(d.get("previousBuild"), VERSION + r" x(?:64|86)") and
                matches(d.get("exit"), r"unclean|0x[0-9a-f]{8}"))
    return (d.get("kind") in ("compiler", "bug", "idea", "other") and text.strip()
            and "previousBuild" not in d and "exit" not in d)


def distinct(pairs):
    result = dict(pairs)
    if len(result) != len(pairs):
        raise ValueError("duplicate key")
    return result


def save(db, data):
    try:
        report = json.loads(data.decode("utf-8"), object_pairs_hook=distinct)
        if not valid(report):
            return 400
        body = json.dumps(report, ensure_ascii=False, separators=(",", ":"))
        body.encode("utf-8")
    except (ValueError, RecursionError):
        return 400
    with db:
        if db.execute("SELECT count(*) FROM reports").fetchone()[0] >= MAX_REPORTS:
            return 503
        db.execute("INSERT INTO reports VALUES(?,?)", (int(time.time()), body))
    return 201


class Receiver(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        code = 400
        try:
            n = int(self.headers.get("Content-Length", "0"))
            if (self.path == PATH and self.headers.get("X-GAMS-Region") == "CN" and
                    self.headers.get("Content-Type") == "application/json" and 0 < n <= LIMIT):
                data = self.rfile.read(n)
                if len(data) == n:
                    code = save(self.server.db, data)
        except ValueError:
            pass
        except (OSError, sqlite3.Error):
            code = 503
        self.send_response(code)
        self.send_header("Content-Length", "0")
        self.end_headers()


class Server(HTTPServer):
    def __init__(self, db, port):
        super().__init__(("127.0.0.1", port), Receiver)
        self.db = db
        db.execute("PRAGMA secure_delete=ON")
        db.execute("CREATE TABLE IF NOT EXISTS reports(received INTEGER NOT NULL, body TEXT NOT NULL)")
        self.next_cleanup = 0
        self.service_actions()

    def get_request(self):
        conn, address = super().get_request()
        conn.settimeout(5)
        return conn, address

    def service_actions(self):
        now = int(time.time())
        if now >= self.next_cleanup:
            with self.db:
                self.db.execute("DELETE FROM reports WHERE received <= ?", (now - AGE,))
            self.next_cleanup = now + 3600

    def handle_error(self, request, client_address):
        # Never log request contents, headers or addresses.
        request.close()


if __name__ == "__main__":
    os.umask(0o077)
    with Server(sqlite3.connect(DB), 18745) as server:
        server.serve_forever()

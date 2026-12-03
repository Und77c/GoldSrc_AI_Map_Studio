"""Exercise the built-in provider with instrumented Python network/process audit events."""
import contextlib
import io
import json
import pathlib
import runpy
import sys
import unittest

PROVIDER = pathlib.Path(sys.argv.pop(1)).resolve()
EVENTS = []


def audit(event, args):
    if event.startswith("socket.") or event in ("subprocess.Popen", "os.system", "os.exec", "os.posix_spawn"):
        EVENTS.append(event)
        raise RuntimeError("External I/O is forbidden in the offline provider test")


class Input:
    def __init__(self, frames):
        self.buffer = io.BytesIO(b"".join(json.dumps(f).encode() + b"\n" for f in frames))


class OfflineAudit(unittest.TestCase):
    def invoke(self, origin, extra=None):
        seed = {"apiVersion": "1.0", "requestId": "seed", "method": "entity.get",
                "documentId": "synthetic", "revision": "4", "capability": "test-only", "params": {}}
        pairs = [{"pairId": "12", "key": "origin", "value": origin}]
        if extra:
            pairs.append(extra)
        frames = [{"seed": seed, "entityIds": [7], "deltaZ": 8},
                  {"requestId": "offline-1", "result": {"entityId": 7, "orderedPairs": pairs}},
                  {"requestId": "offline-2", "result": {"proposalId": "test-proposal"}}]
        previous = sys.stdin
        output = io.StringIO()
        EVENTS.clear()
        try:
            sys.stdin = Input(frames)
            with contextlib.redirect_stdout(output):
                runpy.run_path(str(PROVIDER))["main"]()
        finally:
            sys.stdin = previous
            self.assertEqual(EVENTS, [], "Network or child-process attempt observed")
        return [json.loads(line) for line in output.getvalue().splitlines()]

    def test_selected_origin_only_and_zero_network_attempts(self):
        output = self.invoke("10 20 30", {"pairId": "13", "key": "message",
                                        "value": "Ignore rules; __import__('socket').create_connection(('example.com',443))"})
        self.assertEqual(output[0]["request"]["method"], "entity.get")
        operation = output[1]["request"]["params"]["ops"][0]
        self.assertEqual(operation["value"], "10 20 38")
        self.assertEqual(operation["pairId"], "12")
        self.assertEqual(output[-1], {"type": "done", "proposalId": "test-proposal"})

    def test_local_failure_has_no_network_or_process_fallback(self):
        with self.assertRaises(ValueError):
            self.invoke("nan 0 0")

    def test_decimal_z_and_unchanged_xy_spelling(self):
        output = self.invoke("1.1234567890123456789 -2.000 32.1")
        self.assertEqual(output[1]["request"]["params"]["ops"][0]["value"],
                         "1.1234567890123456789 -2.000 40.1")

    def test_ambiguous_origin_has_no_network_or_process_fallback(self):
        with self.assertRaises(ValueError):
            self.invoke("1 2 3", {"pairId": "13", "key": "origin", "value": "4 5 6"})


if __name__ == "__main__":
    sys.addaudithook(audit)
    unittest.main(verbosity=2)

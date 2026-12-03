"""Exercise the production Godot peer using a deliberately fragmented v1 control stream."""
import hashlib
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
import time
import uuid


def frame(message):
    data = json.dumps(message).encode()
    return struct.pack(">I", len(data)) + data


def exact(sock, size):
    data = bytearray()
    while len(data) < size:
        part = sock.recv(size - len(data))
        if not part:
            raise EOFError("unexpected disconnect")
        data.extend(part)
    return data


def receive(sock):
    size, = struct.unpack(">I", exact(sock, 4))
    assert 0 < size <= 1048576
    return json.loads(exact(sock, size))


def main(engine, viewer, fixture_tool):
    with tempfile.TemporaryDirectory() as tmp, socket.socket() as listener:
        root = Path(tmp)
        snap = str(uuid.uuid4())
        path = root / (snap + ".json")
        subprocess.run([fixture_tool, "--export-fixture", str(path)], check=True)
        source = json.loads(path.read_bytes())["source_sha256"]
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        listener.bind(("127.0.0.1", 0))
        listener.listen(1)
        listener.settimeout(10)
        nonce = uuid.uuid4().hex
        env = dict(os.environ, GAMS_PREVIEW_ROOT=root.as_posix(), GAMS_PREVIEW_NONCE=nonce,
                   GAMS_PREVIEW_PORT=str(listener.getsockname()[1]))
        process = subprocess.Popen([engine, "--headless", "--path", viewer,
                                    "--log-file", str(root / "godot.log")], env=env)
        try:
            sock, _ = listener.accept()
            with sock:
                sock.settimeout(10)
                hello = receive(sock)
                assert hello["type"] == "hello" and hello["nonce"] == nonce
                session = {"session_id": "test", "protocol_version": "1.0"}
                assert "kz_motion_v1" in hello["capabilities"]
                welcome = frame(dict(session, type="welcome", capabilities=["bsp_scene_v1","kz_motion_v1"]))
                sock.sendall(welcome[:2])
                time.sleep(0.04)
                sock.sendall(welcome[2:])

                def req(i, method, **params):
                    return frame(dict(session, type="request", request_id=str(i), method=method, params=params))

                params = dict(source="bsp", snapshot_id=snap, path=path.name, size=path.stat().st_size,
                              format_version=1, source_sha256=source, sha256=digest)
                sock.sendall(req(1, "open_snapshot", **params))
                assert receive(sock)["ok"]
                ready = receive(sock)
                assert ready["event"] == "scene_ready" and ready["surfaces"] == 1
                # This synthetic BSP has an upward-facing hull split at z=0.
                sim = dict(snapshot_id=snap, start=[0,0,2], air_acceleration=10,
                           profile_hash=ready["kz_profiles"][0], inputs=[[1,0,0,0,False,False]]*300)
                sock.sendall(req(10, "simulate", **dict(sim, profile_hash="wrong")))
                assert receive(sock)["code"] == "INVALID_SIMULATION"
                sock.sendall(req(11, "simulate", **dict(sim, snapshot_id="expired")))
                assert receive(sock)["code"] == "STALE_SNAPSHOT"
                sock.sendall(req(12, "simulate", **dict(sim, inputs=[[1,0,0,None,False,False]])))
                assert receive(sock)["code"] == "INVALID_SIMULATION"
                sock.sendall(req(13, "simulate", **sim) + req(14, "cancel", snapshot_id=snap, trajectory_id="13"))
                assert receive(sock)["ok"] and receive(sock)["ok"]
                assert receive(sock)["code"] == "CANCELLED"
                sock.sendall(req(15, "trajectory_samples",snapshot_id=snap,trajectory_id="13",first=0,count=1))
                assert receive(sock)["code"] == "STALE_TRAJECTORY"
                sock.sendall(req(2, "open_snapshot", **dict(params, sha256="0" * 64)))
                assert receive(sock)["ok"] and receive(sock)["code"] == "HASH_MISMATCH"
                sock.sendall(req(3, "show_collision", snapshot_id="expired"))
                assert receive(sock)["code"] == "STALE_SNAPSHOT"
                # Last good scene still accepts commands after the failed replacement.
                apply = req(4, "set_mode", snapshot_id=snap, mode=2)
                sock.sendall(apply + apply + req(4, "ping"))
                assert receive(sock)["ok"] and receive(sock)["ok"]
                assert receive(sock)["code"] == "ID_CONFLICT"
                sock.sendall(req(5, "open_snapshot", **dict(params, path="../source.map")))
                assert receive(sock)["ok"] and receive(sock)["code"] == "INVALID_SNAPSHOT"
                sock.sendall(req(6, "close_snapshot", snapshot_id=snap) + req(7, "set_mode", snapshot_id=snap, mode=1))
                assert receive(sock)["ok"] and receive(sock)["code"] == "STALE_SNAPSHOT"
                sock.sendall(struct.pack(">I", 1048577))
                assert process.wait(timeout=8) == 2
                assert hashlib.sha256(path.read_bytes()).hexdigest() == digest
                log = (root / "godot.log").read_text(encoding="utf-8")
                assert "SCRIPT ERROR" not in log, log
                print("Fragmented welcome, coalesced requests, hash failure, retained scene, expired IDs,"
                      " duplicate/conflict, path confinement and oversized frame passed.")
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()


if __name__ == "__main__":
    main(*sys.argv[1:])

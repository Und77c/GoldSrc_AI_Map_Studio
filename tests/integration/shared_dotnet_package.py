"""Compare two freshly extracted, trusted Windows x64 releases using synthetic inputs."""
import argparse
import json
import os
from pathlib import Path
from queue import Queue
import subprocess
import tempfile
from threading import Thread
from urllib.request import ProxyHandler, Request, build_opener


def rpc(method, params=None):
    return {"jsonrpc": "2.0", "id": 1, "method": method, "params": params or {}}


def check_http(package, env, work, fixture):
    host = subprocess.Popen([package / "mcp-http/Gams.McpHost.exe", "0"], cwd=work, env=env,
                            stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding="utf-8")
    try:
        ready = Queue()
        Thread(target=lambda: ready.put(host.stdout.readline()), daemon=True).start()
        url = ready.get(timeout=20).strip()
        assert url.startswith("http://127.0.0.1:") and url.endswith("/mcp"), url
        opener = build_opener(ProxyHandler({}))

        def post(message):
            request = Request(url, json.dumps(message).encode(), {"Content-Type": "application/json"})
            with opener.open(request, timeout=25) as response:
                return json.load(response)["result"]

        assert post(rpc("initialize"))["serverInfo"]["name"] == "gams-map-studio"
        assert "inspect_map" in {t["name"] for t in post(rpc("tools/list"))["tools"]}
        result = post(rpc("tools/call", {"name": "inspect_map", "arguments": {"path": str(fixture)}}))
        assert not result["isError"] and json.loads(result["content"][0]["text"])["entities"] == 3
        host.stdin.close()
        assert host.wait(timeout=10) == 0
    finally:
        if host.poll() is None:
            host.kill()
            host.wait()
        host.stdin.close()
        host.stdout.close()


def compare(original, slim, work):
    fixtures = Path(__file__).resolve().parents[1] / "fixtures/map_import"
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith(("DOTNET_", "COREHOST_", "QT_", "QML"))}
    env.update(PATH=str(Path(os.environ["SystemRoot"]) / "System32"), TEMP=str(work), TMP=str(work),
               DOTNET_ROOT=str(work / "absent"), DOTNET_ROOT_X64=str(work / "absent"), DOTNET_MULTILEVEL_LOOKUP="0")
    subprocess.run([slim / "gams.exe", "--smoke-test"], cwd=work, env=env, check=True, timeout=40)
    for source in sorted(fixtures.iterdir()):
        if source.suffix not in {".jmf", ".vmf", ".rmf"}:
            continue
        for label, package in [("original", original), ("slim", slim)]:
            output = work / f"{source.name}-{label}.map"
            trace = work / f"{label}-{source.name}.trace"
            subprocess.run([package / "map-import/Gams.MapImport.exe", source, output], cwd=work, check=True,
                           timeout=25, env=dict(env, COREHOST_TRACE="1", COREHOST_TRACEFILE=str(trace)))
            if label == "slim":
                assert output.read_bytes() == (work / f"{source.name}-original.map").read_bytes()
                check_runtime(trace, slim)
    http_trace = work / "http.trace"
    check_http(slim, dict(env, COREHOST_TRACE="1", COREHOST_TRACEFILE=str(http_trace)), work, fixtures / "room.rmf")
    check_runtime(http_trace, slim)


def check_runtime(trace, package):
    path = str(package / "mcp-http/coreclr.dll").casefold()
    lines = trace.read_text(encoding="utf-8", errors="replace").casefold().splitlines()
    loaded = [line for line in lines if line.startswith("coreclr path = ")]
    # The Windows host can write '?' for non-ASCII directory names in its diagnostic trace.
    ascii_path = path.encode("ascii", errors="replace").decode("ascii")
    assert loaded and all(path in line or ascii_path in line for line in loaded), loaded


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("original", type=Path)
    parser.add_argument("slim", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.slim.resolve().parent) as work:
        compare(args.original.resolve(), args.slim.resolve(), Path(work))
    print("Passed editor startup, byte-identical imports, HTTP initialization/list/inspection/shutdown and private runtime traces.")

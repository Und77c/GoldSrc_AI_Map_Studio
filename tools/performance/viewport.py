"""Run the native GAMS viewport benchmark on prepared, local scene copies."""
import argparse
import csv
import hashlib
import json
import math
import os
from pathlib import Path
import statistics
import subprocess

def metrics(ns):
    ms = sorted(t / 1e6 for t in ns)
    n = len(ms)
    def low(p):
        return 1000 / statistics.mean(ms[-math.ceil(n * p):])
    return dict(n=n, fps=1000 / statistics.mean(ms), low1=low(.01), low01=low(.001),
                p50=statistics.median(ms), p95=ms[math.ceil(.95*n)-1], p99=ms[math.ceil(.99*n)-1],
                max=max(ms), over16=sum(t > 16.67 for t in ms)/n, over33=sum(t > 33.33 for t in ms)/n,
                over50=sum(t > 50 for t in ms))

def run(args):
    root = args.build.resolve()
    output = root / args.label
    output.mkdir(exist_ok=False)
    results = {}
    for i in range(args.repeat):
        for name in args.scenes:
            path = root / "scenes" / name / (name + ".map")
            out = output / f"{name}-{i}"
            print(out.name, flush=True)
            env = {k:v for k,v in os.environ.items() if not k.startswith(("GAMS_BENCH_", "GAMS_VIEW_BENCHMARK", "GAMS_VIEW_TRACE"))}
            env.update(QT_QPA_PLATFORM="windows", QT_WIDGETS_RHI=str(args.compose), QT_WIDGETS_RHI_BACKEND="vulkan",
                       GAMS_SYNTHETIC_VIEW_BENCHMARK=str(path),
                       GAMS_BENCH_STATIC="1", GAMS_VIEW_BENCHMARK_IMAGE=str(out.with_suffix(".png")),
                       GAMS_BENCH_CSV=str(out.with_suffix(".csv")))
            env["GAMS_BENCH_RICH" if name == "grid-rich" else "GAMS_BENCH_MAP"] = "1"
            for key in ("largeCache","spatialCulling","batchTextures"):
                if getattr(args,key) is not None:
                    env["GAMS_BENCH_"+key] = str(getattr(args,key))
            env["GAMS_BENCH_DIRECT"] = str(args.direct)
            if args.native:
                env["GAMS_BENCH_NATIVE"] = "1"
            if args.route:
                env["GAMS_BENCH_ROUTE"] = "1"
            if args.trace:
                env.update(GAMS_VIEW_TRACE="1", QT_FORCE_STDERR_LOGGING="1")
            env.update(GAMS_BENCH_WARM_MS=str(args.warm*1000), GAMS_BENCH_TURN_MS=str(args.seconds*1000))
            with out.with_suffix(".log").open("wb") as log:
                result = subprocess.run([root / args.exe, "--gtest_filter=EditorLayoutTest.FixedCameraViewportBenchmark"],
                                        env=env, stdout=log, stderr=subprocess.STDOUT, timeout=300+args.warm+args.seconds)
            if result.returncode:
                print("FAILED", result.returncode, flush=True)
                continue
            with out.with_suffix(".csv").open() as f:
                rows = list(csv.DictReader(f))
            stages = ("fixed", "turn", "click") + (("spin", "forward", "climb") if args.route else ())
            data = {s:metrics([int(r["ns"]) for r in rows if r["stage"] == s]) for s in stages}
            data["file_size"] = path.stat().st_size
            data["settings"] = {key: getattr(args, key) for key in (
                "api", "native", "direct", "compose", "trace", "warm", "seconds", "route", "largeCache", "spatialCulling", "batchTextures")}
            data["map_sha256"] = hashlib.sha256(path.read_bytes()).hexdigest()
            data["png_sha256"] = hashlib.sha256(out.with_suffix(".png").read_bytes()).hexdigest()
            results.setdefault(name, []).append(data)
            (output / "results.json").write_text(json.dumps(results, indent=2))
            print(round(data["turn"]["fps"],1), flush=True)
    if sum(map(len, results.values())) != args.repeat * len(args.scenes):
        raise SystemExit("Incomplete run. Check per-scene logs.")

if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("build", type=Path)
    p.add_argument("label")
    p.add_argument("scenes", nargs="+")
    p.add_argument("--repeat", type=int, default=3)
    p.add_argument("--exe", default="gams_ui_tests.exe")
    p.add_argument("--api", choices=["vulkan"], default="vulkan")
    p.add_argument("--route", action="store_true")
    p.add_argument("--compose",type=int,choices=(0,1),default=0,help="Qt window compositor only, 0 raster / 1 Vulkan")
    p.add_argument("--direct",type=int,choices=(0,1),default=0,help="Opt in to native Vulkan presentation")
    p.add_argument("--native",action="store_true",help="1920x1080, verifies the actual GPU target at 100% scale")
    p.add_argument("--trace", action="store_true")
    p.add_argument("--warm",type=int,default=0)
    p.add_argument("--seconds",type=int,default=0)
    for name in ("largeCache","spatialCulling","batchTextures"):
        p.add_argument("--"+name,type=int,choices=(0,1))
    run(p.parse_args())

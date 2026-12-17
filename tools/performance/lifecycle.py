"""Sample the same editor process after pairs of read-only QA map loads. Requires psutil."""
import argparse
import csv
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
import os
from pathlib import Path
import subprocess
import sys
import threading
import time
import psutil

def measure_ui(pid, stop, samples):
    """Time a no-op in the GUI thread of the single retained QA window."""
    import win32gui
    import win32process
    import win32con
    handles = []

    def collect(hwnd, _):
        if win32gui.IsWindowVisible(hwnd) and win32process.GetWindowThreadProcessId(hwnd)[1] == pid:
            handles.append(hwnd)
    win32gui.EnumWindows(collect, None)
    def area(hwnd):
        _, _, width, height = win32gui.GetClientRect(hwnd)
        return width * height
    if not handles:
        raise RuntimeError("No QA window")
    window = max(handles, key=area)
    origin = time.perf_counter_ns()
    while not stop.wait(.005):
        if win32process.GetWindowThreadProcessId(window)[1] != pid:
            raise RuntimeError("Lost QA window")
        begin = time.perf_counter_ns()
        win32gui.SendMessageTimeout(window, win32con.WM_NULL, 0, 0, win32con.SMTO_BLOCK, 2000)
        samples.append(((begin-origin)/1e6, (time.perf_counter_ns()-begin)/1e6))


def main():
    # Qt and the host console can use different encodings on Windows.
    # A diagnostic should never abort the process sampling loop.
    sys.stdout.reconfigure(errors="backslashreplace")
    parser = argparse.ArgumentParser()
    parser.add_argument("build",type=Path)
    parser.add_argument("label")
    parser.add_argument("--loads",type=int,default=20,help="Even number of map loads, at least 20")
    parser.add_argument("--seconds",type=int,default=0)
    parser.add_argument("--exe",default="gams_ui_tests.exe")
    parser.add_argument("--settled",action="store_true",
                        help="Sample 100 ms into the 150 ms post-close event loop")
    parser.add_argument("--compose",type=int,choices=(0,1),default=0)
    parser.add_argument("--direct",action="store_true",help="Exercise the native presenter with arte_drift and Cinema")
    parser.add_argument("--reuse",action="store_true",help="Keep one window open across all loads")
    parser.add_argument("--check-handles",action="store_true")
    parser.add_argument("--ui-probe", action="store_true",
                        help="Measure an optional Windows GUI no-op between the first and last pair of loads")
    args = parser.parse_args()
    if args.ui_probe and (not args.reuse or args.seconds or sys.platform != "win32"):
        parser.error("--ui-probe requires Windows, --reuse and a fixed load count")
    if args.loads < 20 or args.loads % 2:
        parser.error("--loads must be even and at least 20")
    build = args.build.resolve()
    env = dict(os.environ,QT_QPA_PLATFORM="windows",QT_WIDGETS_RHI=str(args.compose),QT_WIDGETS_RHI_BACKEND="vulkan",
               GAMS_BENCH_DIRECT=str(int(args.direct)), GAMS_PERF_SCENES=str(build/"scenes"), GAMS_SOAK_SECONDS=str(args.seconds), GAMS_SOAK_LOADS=str(args.loads))
    for flag in ("GAMS_KEEP_WINDOW", "GAMS_CHECK_HANDLES"):
        env.pop(flag, None)
    if args.reuse:
        env["GAMS_KEEP_WINDOW"]="1"
    if args.check_handles:
        env["GAMS_CHECK_HANDLES"]="1"
    command = [build/args.exe,"--gtest_filter=EditorLayoutTest.LargeMapLifecycle"]
    with (build/(args.label+".csv")).open("x",newline="") as output:
        rows = csv.writer(output)
        rows.writerow(["loaded_maps" if args.reuse else "closed_maps","elapsed_ms","rss_bytes","private_bytes","handles"])
        with subprocess.Popen(command,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT) as app, ExitStack() as probes:
            process = psutil.Process(app.pid)
            observed = 0
            if args.ui_probe:
                stop = threading.Event()
                samples = []
                pool = probes.enter_context(ThreadPoolExecutor(max_workers=1))
                probes.callback(stop.set)
                task = None
            for raw in app.stdout:
                line = raw.decode(errors="replace").strip()
                print(line,flush=True)
                if line.startswith("idle="):
                    memory = process.memory_info()
                    print(f"idle_rss={memory.rss} idle_private={memory.private} idle_handles={process.num_handles()}", flush=True)
                if line.startswith(("closed=","loaded=")):
                    values = [int(field.split("=")[1]) for field in line.split()]
                    observed = values[0]
                    if args.ui_probe:
                        if observed == 2:
                            task = pool.submit(measure_ui, app.pid, stop, samples)
                        if observed >= args.loads:
                            stop.set()
                    if args.settled:
                        time.sleep(.1)
                    memory = process.memory_info()
                    rows.writerow([*values,memory.rss,memory.private,process.num_handles()])
                    output.flush()
            if args.ui_probe:
                stop.set()
                if task is None:
                    raise RuntimeError("No load notifications")
                task.result()
                if not samples:
                    raise RuntimeError("No GUI samples")
                with (build/(args.label+".ui.csv")).open("x", newline="") as stream:
                    writer = csv.writer(stream)
                    writer.writerow(["relative_ms","response_ms"])
                    writer.writerows(samples)
            if app.wait():
                raise SystemExit(app.returncode)
            if observed < args.loads:
                raise SystemExit(f"Expected {args.loads} loads, observed {observed}")

if __name__ == "__main__":
    main()

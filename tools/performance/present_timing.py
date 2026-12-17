"""Pair isolated wheel events with CPU return from Vulkan endFrame and a DXGI desktop change."""
import argparse
from bisect import bisect_left, bisect_right
import csv
from pathlib import Path
import re

from compare_display import analyse


def split_delay(sent, response, returns):
    """Require one unambiguous submit between input and desktop change."""
    a = bisect_left(returns, sent)
    b = bisect_right(returns, sent + response)
    if b - a != 1:
        return None, None
    before = returns[a] - sent
    return before, response - before


def export(run, output):
    singles = []
    analyse(run, singles)
    origin = float((run / "clock.txt").read_text(encoding="ascii"))
    log = (run / "launch.log").read_text(encoding="utf8", errors="replace")
    if not re.search(r"external paints \d+ checked [1-9]\d* fallback 0\b", log):
        raise ValueError("Direct presentation not verified")
    returns = [(float(t) - origin) * 1000 for t in re.findall(r"present acquire_ns=.*? qpc=([\d.]+)", log)]
    if not returns or returns != sorted(returns):
        raise ValueError("Missing or non-monotone presentation trace")
    with (run / "events.csv").open() as stream:
        inputs = [float(r["time_ms"]) for r in csv.DictReader(stream) if r["i"] == "single"]
    rows = []
    for sent, (label, index, response) in zip(inputs, singles, strict=True):
        rows.append([label, index, response, *split_delay(sent, response, returns)])
    if not any(row[3] is not None for row in rows):
        raise ValueError("No isolated steps could be matched")
    with output.open("x", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["run", "step", "desktop_ms", "through_submit_ms", "after_submit_ms"])
        writer.writerows(rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    export(args.run, args.output)

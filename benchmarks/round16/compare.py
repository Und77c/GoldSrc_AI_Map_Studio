"""Compare two runs per mode. Pass the directory containing the eight CSV files."""
import csv
import math
from pathlib import Path
from statistics import median
import sys


def read(root, name):
    with (root / (name + ".csv")).open(encoding="utf-8-sig", newline="") as source:
        rows = list(csv.DictReader(source))
    for phase, count in {"overview": 180, "route": 180, "step": 600, "click": 48, "enter": 1}.items():
        if sum(row["phase"] == phase for row in rows) != count:
            raise ValueError(f"{name} incomplete {phase}")
    return rows


def signature(rows):
    return [(r["phase"], r["index"], r["lines"], r["hash"]) for r in rows if r["lines"]]


def compare(root):
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["mode", "version", "phase", "metric", "samples", "median", "p95", "p99", "max",
                     "under_5ms", "over_16_67ms"])
    reference = None
    for mode, before, after in [("qt", "base", "vk"), ("direct", "bd", "dir")]:
        for version, prefix in [("before", before), ("after", after)]:
            runs = [read(root, prefix + str(i)) for i in (1, 2)]
            for run in runs:
                current = signature(run)
                if len(current) != 360 or sum(bool(r[-1]) for r in current) != 24:
                    raise ValueError("missing line counts or image digests")
                if reference is None:
                    reference = current
                if current != reference:
                    raise ValueError(f"{prefix} geometry or image mismatch")
            for phase in ["step", "overview", "route", "click", "wire", "enter", "walk", "flight"]:
                for key in (["ms", "gpu_ms", "visibility_ms"] if phase in ("overview", "route") else ["ms"]):
                    values = sorted(float(row[key]) for run in runs for row in run if row["phase"] == phase)
                    n = len(values)
                    stats = [median(values), values[math.ceil(n*.95)-1], values[math.ceil(n*.99)-1], values[-1]]
                    writer.writerow([mode, version, phase, key, n, *[f"{x:.5f}" for x in stats],
                                     sum(x < 5 for x in values), sum(x > 1000/60 for x in values)])


if __name__ == "__main__":
    compare(Path(sys.argv[1]))

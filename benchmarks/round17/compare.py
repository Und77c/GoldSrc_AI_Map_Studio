"""Compare the four local MAP copies. No map data or rendered images are exported."""
import csv
import math
from pathlib import Path
from statistics import median
import sys


MAPS = ("1930te_v2", "cj_1937_Cinema", "arte_drift", "arte_dela")


def read(root, tag, scene, fixed):
    path = root / f"{tag}-{scene}.csv"
    with path.open(encoding="utf-8-sig", newline="") as source:
        rows = list(csv.DictReader(source))
    expected = {"draw": 256, "click": 48, "enter": 1, "image": 16}
    if fixed:
        expected.update(cold=128, warm=128, f5image=32)
    for phase, count in expected.items():
        if sum(r["phase"] == phase for r in rows) != count:
            raise ValueError(f"{path} incomplete {phase}")
    for phase in (["wire"] if fixed else ["moving", "flight"]):
        if not any(r["phase"] == phase and r["ms"] for r in rows):
            raise ValueError(f"{path} missing {phase}")
    for phase, step in (("image", 16), ("f5image", 8)):
        if phase in expected:
            indices = [int(r["index"]) for r in rows if r["phase"] == phase]
            if indices != list(range(0, 256, step)):
                raise ValueError(f"{path} unexpected {phase} indices")
    return rows


def compare(root):
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["map", "version", "phase", "n", "median_ms", "p95_ms", "p99_ms", "max_ms", "over_16_67ms"])
    for scene in MAPS:
        images = {}
        for version, prefix, fixed in [("before", "old", True), ("after", "new", True),
                                       ("before", "walk", False), ("after", "live", False)]:
            runs = [read(root, prefix + str(i), scene, fixed) for i in (1, 2)]
            for run in runs:
                for r in run:
                    if r["phase"] not in ("image", "f5image"):
                        continue
                    key = r["phase"], r["index"]
                    digest = r["hash"]
                    if len(digest) != 64 or images.setdefault(key, digest) != digest:
                        raise ValueError(f"{scene} {prefix} image mismatch at {key}")
            phases = ("draw", "click", "wire", "enter", "cold", "warm") if fixed else ("moving", "flight")
            for phase in phases:
                values = sorted(float(r["ms"]) for run in runs for r in run if r["phase"] == phase)
                n = len(values)
                stats = [median(values), values[math.ceil(n*.95)-1], values[math.ceil(n*.99)-1], values[-1]]
                writer.writerow([scene, version, phase, n, *[f"{v:.4f}" for v in stats],
                                 sum(v > 1000/60 for v in values)])


if __name__ == "__main__":
    compare(Path(sys.argv[1]))

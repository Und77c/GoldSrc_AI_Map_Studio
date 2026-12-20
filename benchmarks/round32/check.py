"""Verify saved F5 samples and print median / nearest-rank P95 in milliseconds."""
import csv
from math import ceil
from pathlib import Path
from statistics import median


def read(name):
    with Path(__file__).with_name(name).open(encoding="utf-8") as f:
        return list(csv.DictReader(f))


def show(label, values):
    p95 = sorted(values)[ceil(.95 * len(values)) - 1]
    print(label, len(values), f"{median(values):.2f} / {p95:.2f}")


timings = read("timings.csv")
trace = read("trace.csv")
for run in ("prism1", "prism2", "box", "large", "trace", "heavy"):
    images = [r for r in timings if r["run"] == run and r["phase"] == "f5image"]
    assert {(r["version"], r["step"]) for r in images} == {
        (v, i) for v in ("before", "after") for i in ("0", "1")}
    assert len(images) == 4 and len({r["hash"] for r in images}) == 1
    assert len(images[0]["hash"]) == 64

for run in ("trace", "heavy"):
    rows = [r for r in trace if r["run"] == run]
    assert len(rows) == 32
    for old, new in zip(rows[:16], rows[16:]):
        assert old["version"] == "before" and new["version"] == "after"
        for field in ("lap", "step", "passes", "lanes", "submitted", "geometry_bytes"):
            assert old[field] == new[field], (run, field, old, new)
    for lap in ("0", "1"):
        for version in ("before", "after"):
            group = [r for r in rows if r["lap"] == lap and r["version"] == version]
            assert [int(r["step"]) for r in group] == list(range(0, 24, 3))
            show(f"{run} lap {lap} {version} lighting", [int(r["sample_us"])/1000 for r in group])

for runs in (("prism1", "prism2"), ("box",), ("large",)):
    counts = (3, 3, 8, 8) if runs == ("large",) else (24, 12, 24, 24)
    for phase, count in zip(("wire", "click", "cold", "warm"), counts):
        for version in ("before", "after"):
            values = []
            for run in runs:
                group = [r for r in timings if r["run"] == run and r["phase"] == phase
                         and r["version"] == version]
                assert len(group) == count
                values.extend(float(r["ms"]) for r in group)
            show(f"{'+'.join(runs)} {phase} {version}", values)

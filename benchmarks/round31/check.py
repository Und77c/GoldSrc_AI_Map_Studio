"""Check the saved Vulkan F5 comparison without starting the application."""
import csv
import math
from pathlib import Path
from statistics import median


def read(name):
    with Path(__file__).with_name(name).open(encoding="utf-8") as file:
        return list(csv.DictReader(file))


def summary(values):
    return median(values), sorted(values)[math.ceil(.95 * len(values)) - 1]


timings = read("timings.csv")
for run in ("prism1", "prism2", "box", "large", "trace"):
    images = [r for r in timings if r["run"] == run and r["phase"] == "f5image"]
    assert len(images) == 4 and len({r["hash"] for r in images}) == 1
    assert len(images[0]["hash"]) == 64

trace = read("trace.csv")
before = [r for r in trace if r["run"] == "before-trace"]
after = [r for r in trace if r["run"] == "after-trace"]
assert len(before) == len(after) == 16
for old, new in zip(before, after):
    for field in ("lap", "step", "lanes", "passes", "submitted"):
        assert old[field] == new[field]
    assert int(new["geometry_bytes"]) < int(old["geometry_bytes"])

for version in ("before", "after"):
    print(version, "geometry bytes", summary([int(r["geometry_bytes"]) for r in trace
                                              if r["run"] == version + "-trace"]))
    for runs, counts in [(("prism1", "prism2"), (24, 12, 24, 24)),
                         (("box",), (24, 12, 24, 24)), (("large",), (3, 3, 8, 8))]:
        for phase, count in zip(("wire", "click", "cold", "warm"), counts):
            values = []
            for run in runs:
                samples = [r for r in timings if r["version"] == version
                           and r["run"] == run and r["phase"] == phase]
                assert len(samples) == count
                values.extend(float(r["ms"]) for r in samples)
            p50, p95 = summary(values)
            print(version, "+".join(runs), phase, len(values), f"{p50:.2f} / {p95:.2f} ms")

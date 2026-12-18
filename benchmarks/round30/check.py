"""Verify the two recorded stress runs without opening the MAPs or starting Qt."""
import csv
import math
import statistics
from pathlib import Path

here = Path(__file__).resolve().parent


def read(name, folder=here):
    with (folder / (name + ".csv")).open(encoding="utf-8") as file:
        return list(csv.DictReader(file))


def snapshots(folder):
    return {(r["run"], r["step"]): r["hash"] for r in read("timings", folder)
            if r["phase"] == "f5image"}


images = snapshots(here)
previous = snapshots(here.parent / "round29")
assert len(previous) == 22 and previous.items() <= images.items()
assert images.keys() - previous.keys() == {("8323572_a", "0"), ("8323572_a", "1")}
assert all(len(value) == 64 and images[run, "0"] == value for (run, _), value in images.items())
timings = read("timings")
for row in read("summary"):
    phase = row["phase"]
    values = [float(t["ms"]) for t in timings if t["run"] == row["run"]
              and t["phase"] == ("cold" if phase == "turn" else phase)]
    if phase == "turn":
        values = values[:1]
    assert len(values) == int(row["n"])
    assert abs(statistics.median(values) - float(row["median_ms"])) <= .000051
    assert sorted(values)[math.ceil(.95 * len(values))-1] == float(row["p95_ms"])

wire = read("wire")
assert len(wire) == 15 and all(int(r["geometry_bytes"]) == 0 for r in wire)
trace = read("trace")
assert len(trace) == 80
for row in trace:
    assert 0 < int(row["submitted"]) <= int(row["queued"])
    if row["run"] != "65536_trace":
        assert int(row["lanes"]) == 6 and int(row["passes"]) >= 1
    if row["run"] in ("7190226_trace", "8323572_trace"):
        assert int(row["passes"]) > 1
print("Verified 22 baseline snapshots, 2 additional snapshots, 15 wire redraws and 80 F5 steps.")

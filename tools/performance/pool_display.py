"""Pool complete runs from compare_display.py --intervals, without joining clocks."""
import argparse
from collections import Counter
import csv
import math
from pathlib import Path
from statistics import median

from viewport import metrics


def pool(label, names, runs, intervals, singles):
    selected = set(names)
    rows = [r for r in runs if r["run"] in selected]
    if not names or len(selected) != len(names) or Counter(r["run"] for r in rows) != Counter(names):
        raise ValueError(f"{label}: unknown or duplicate run")

    def samples(records, key, count):
        records = [r for r in records if r["run"] in selected]
        if Counter(r["run"] for r in records) != {r["run"]: int(r[count]) for r in rows}:
            raise ValueError(f"{label}: incomplete {key} data")
        return [float(r[key]) for r in records]

    def mid(key):
        return median(float(r[key]) for r in rows)

    gaps = samples(intervals, "interval_ms", "n")
    delays = sorted(samples(singles, "response_ms", "single_n"))
    return dict(group=label, **metrics([t * 1e6 for t in gaps]),
                long16=sum(t > 16.67 for t in gaps), long33=sum(t > 33.33 for t in gaps),
                medianLow=mid("low1"), medianUpdates=mid("fps"), single_n=len(delays),
                single_p50=median(delays), single_p95=delays[math.ceil(len(delays)*.95)-1],
                cpu=mid("cpu"), workingMiB=mid("rss")/1048576, privateMiB=mid("private")/1048576)


def read(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        return list(csv.DictReader(stream))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--group", nargs="+", action="append", required=True,
                        help="A label followed by exact run names. Repeat for each build.")
    args = parser.parse_args()
    runs = read(args.source)
    intervals = read(args.source.with_suffix(".intervals.csv"))
    singles = read(args.source.with_suffix(".singles.csv"))
    results = [pool(label, names, runs, intervals, singles) for label, *names in args.group]
    with args.output.open("x", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=results[0].keys())
        writer.writeheader()
        writer.writerows(results)

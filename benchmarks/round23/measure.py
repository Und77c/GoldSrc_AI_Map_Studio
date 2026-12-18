"""Compare F5 with round 22 and check the smaller scene against round 21."""
import csv
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "round22"))
from summarize import main
from compare import read_run, summarize


def reef_comparison(root):
    yield ["round", "phase", "n", "median_ms", "p95_ms", "max_ms", "over_60hz"]
    reference = None
    for version, prefix in ((21, "ref"), (22, "reefOld"), (23, "reefNew")):
        runs = []
        for i in (1, 2):
            tag = f"{prefix}{i}"
            data, images = read_run(root, tag, 6234, "884,-2063.5,1472")
            if reference is None:
                reference = images
            if images != reference:
                raise ValueError(f"{tag}: Reef image changed")
            runs.append(data)
        for phase in ("enter", "cold0", "cold", "warm0", "warm"):
            yield [version, phase, *summarize(x for r in runs for x in r[phase].values())]


if __name__ == "__main__":
    root, out = map(Path, sys.argv[1:])
    comparison = list(reef_comparison(root))
    main(root, out)
    with (out / "reef.csv").open("w", newline="") as f:
        csv.writer(f, lineterminator="\n").writerows(comparison)

"""Recheck the two Windows MapMotion builds and split out brush preparation."""
import csv
from pathlib import Path
import sys

# Preserve round 21's phase definitions, sampling checks and percentile rules.
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "round21"))
from compare import compare


def segments(root, scene, version):
    prefix = "reefTrace" if scene == "Reef" else "trace"
    lines = (root / f"{prefix}{version.capitalize()}.log").read_text(encoding="utf-8", errors="replace").splitlines()
    frames = []
    samples = None
    for line in lines:
        if line.startswith("r22lit "):
            samples = dict(field.split("=") for field in line.split()[1:])
        elif line.startswith("r12cpu "):
            total = int(line.split()[1].split("=")[1])
            sample, submit, queued, kept = (int((samples or {}).get(key, 0))
                                            for key in ("sample_us", "submit_us", "queued", "submitted"))
            frames.append([total, sample, submit, total-sample-submit, queued, kept])
            samples = None
        elif line.startswith("eye="):
            frames = frames[-1:]
    if len(frames) != 289 or any(min(row) < 0 or not row[4] or row[5] > row[4] for row in frames):
        raise ValueError(f"Incomplete lighting trace for {scene} {version}")
    # After each set of eight measured steps there is one extra paint, just
    # after the first step of the set. Exclude those 16 paints per lap.
    for phase, offset in (("enter", 0), ("cold", 1), ("warm", 145)):
        for step in range(1 if phase == "enter" else 128):
            yield [scene, version, phase, step, *frames[offset + step + (step+7)//8]]


def main(root, out):
    rows = [["scene", "version", "phase", "step", "brushes_us", "sample_us",
             "submit_us", "other_us", "queued_faces", "submitted_faces"]]
    for scene in ("Abyss_mdl", "Reef"):
        for version in ("old", "new"):
            rows.extend(segments(root, scene, version))
    compare(root, out)
    with (out / "brushes.csv").open("w", newline="") as f:
        csv.writer(f, lineterminator="\n").writerows(rows)


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]))

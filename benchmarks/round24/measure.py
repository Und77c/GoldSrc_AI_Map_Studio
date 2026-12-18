"""Validate interleaved MapMotion replays, then report pooled and per-process timings."""
import csv
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "round22"))
from summarize import segments
from compare import read_run, summarize, trace


def device(root, tag):
    lines = (root / f"{tag}.log").read_text(encoding="utf-8", errors="replace").splitlines()
    matches = [line.split("Vulkan", 1)[1] for line in lines
               if line.startswith("F5 ") and "Vulkan" in line and line.endswith("1004x647")]
    if len(matches) != 1:
        raise ValueError(f"{tag}: missing or ambiguous Vulkan device")
    return matches[0]


def checked_run(root, tag, brushes, eye):
    data, images = read_run(root, tag, brushes, eye)
    seen = set()
    with (root / f"{tag}.csv").open(newline="") as stream:
        for row in csv.DictReader(stream):
            key = row["phase"], int(row["index"])
            if key in seen:
                raise ValueError(f"{tag}: duplicate {key}")
            seen.add(key)
    if any(not re.fullmatch("[0-9a-f]{64}", digest) for digest in images.values()):
        raise ValueError(f"{tag}: invalid image hash")
    if eye:
        for i in range(0, 128, 8):
            if images["f5image", i] != images["f5image", i+128]:
                raise ValueError(f"{tag}: second lap changed at {i}")
    return data, images


def breakdown(root, scene, version):
    prefix = "reefTrace" if scene == "Reef" else "trace"
    tag = prefix + version.capitalize()
    log = (root / f"{tag}.log").read_text(encoding="utf-8", errors="replace")
    timings = [dict(field.split("=") for field in line.split()[1:])
               for line in log.splitlines() if line.startswith("r24walk ")]
    if len(timings) != 289:
        raise ValueError(f"{tag}: expected 289 walk paints")
    keys = ("brush_test_us", "transform_us", "mask_us", "enqueue_us", "vertices",
            "compact_us", "ahead_us")
    for row in segments(root, scene, version):
        phase, step = row[2:4]
        # The harness performs an extra screenshot paint after steps 0, 8, 16, ...
        index = {"enter": 0, "cold": 1, "warm": 145}[phase] + step + (step+7)//8
        fields = timings[index]
        lanes = int(fields.get("lanes", 1))
        metrics = [int(fields[key]) for key in keys]
        if min(metrics) < 0 or lanes < 1:
            raise ValueError(f"{tag}: invalid counters at paint {index}")
        yield [*row, *metrics, lanes, fields.get("traversal_us", "") if lanes > 1 else "",
               fields.get("merge_us", "") if lanes > 1 else ""]


def main(root, out, initial=False):
    reef_runs = 2 if initial else 4
    columns = ["n", "median_ms", "p95_ms", "max_ms", "over_60hz"]
    summary = [["scene", "round", "phase", *columns]]
    runs = [["scene", "round", "tag", "phase", *columns]]
    steps = [["scene", "round", "tag", "phase", "step", "ms"]]
    images = [["scene", "phase", "index", "matching_runs", "sha256"]]
    diagnostic = [["scene", "version", "phase", "paints", "geometry_bytes", "texture_bytes",
                   "texture_creates", "vertex_creates", "brushes_us", "record_ms"]]
    brushes = [["scene", "version", "phase", "step", "brushes_us", "sample_us", "submit_us",
                "other_us", "queued_faces", "submitted_faces", "brush_test_sum_us",
                "transform_sum_us", "mask_sum_us", "enqueue_sum_us", "vertices", "compact_us",
                "ahead_us", "lanes", "traversal_us", "merge_us"]]
    expected_device = device(root, "old1")
    for scene, count, eye, groups in (
        ("Abyss_mdl", 38802, "808,-2082,1482",
         [(22, "ref", 2), (23, "old", 4), (24, "new", 4)]),
        ("Reef", 6234, "884,-2063.5,1472",
         [(23, "reefOld", reef_runs), (24, "reefNew", reef_runs)]),
        ("Reef-live", 6234, None, [(23, "liveOld", 2), (24, "liveNew", 2)]),
    ):
        reference = None
        phases = ("enter", "cold0", "cold", "warm0", "warm", "draw", "wire", "click") if eye else ("moving", "flight")
        for version, prefix, n in groups:
            pooled = {phase: [] for phase in phases}
            for i in range(1, n+1):
                tag = prefix + str(i)
                if device(root, tag) != expected_device:
                    raise ValueError(f"{tag}: Vulkan device changed")
                data, hashes = checked_run(root, tag, count, eye)
                if reference is None:
                    reference = hashes
                if hashes != reference:
                    raise ValueError(f"{tag}: image changed relative to {scene} reference")
                for phase in phases:
                    values = data[phase]
                    pooled[phase].extend(values.values())
                    runs.append([scene, version, tag, phase, *summarize(values.values())])
                    if phase in ("cold", "warm"):
                        steps.extend([scene, version, tag, phase, j % 128, ms] for j, ms in values.items())
            for phase in phases:
                summary.append([scene, version, phase, *summarize(pooled[phase])])
        if eye:
            total = sum(n for _, _, n in groups)
            images.extend([scene, phase, i, total, digest] for (phase, i), digest in reference.items())
            for version in ("old", "new"):
                tag = ("reefTrace" if scene == "Reef" else "trace") + version.capitalize()
                if device(root, tag) != expected_device:
                    raise ValueError(f"{tag}: trace device changed")
                with (root / f"{tag}.csv").open(newline="") as stream:
                    hashes = {(r["phase"], int(r["index"])): r["hash"] for r in csv.DictReader(stream) if r["hash"]}
                if hashes != reference:
                    raise ValueError(f"{tag}: trace image changed")
                brushes.extend(breakdown(root, scene, version))
                diagnostic.extend(trace(root, version, scene))
    out.mkdir(parents=True, exist_ok=True)
    for name, rows in (("summary", summary), ("runs", runs), ("steps", steps), ("images", images),
                       ("brushes", brushes), ("diagnostic", diagnostic)):
        with (out / f"{name}.csv").open("w", newline="") as stream:
            csv.writer(stream, lineterminator="\n").writerows(rows)


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--initial", action="store_true", help="Use two Reef runs per build before the final change")
    args = parser.parse_args()
    main(args.root, args.out, args.initial)

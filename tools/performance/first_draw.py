"""Export the first scene upload after openMap from viewport.py --native --trace."""
import argparse
import csv
import json
from pathlib import Path
import re


def first_draw(log):
    def require(pattern, text):
        match = re.search(pattern, text, re.MULTILINE)
        if not match:
            raise ValueError(f"Missing trace field {pattern}")
        return match

    opened = require(r"^open_ms=([\d.]+)", log)
    scene = log[opened.end():]
    upload = require(r"^upload frame_us=(\d+) record_us=(\d+) finish_us=(\d+) geometry=(\d+) textures=(\d+)", scene)
    before, after = scene[:upload.start()], scene[upload.end():]
    # Older traces do not split recording into phases. Leave absent fields
    # empty so a missing measurement cannot be mistaken for a zero cost.
    records = re.findall(r"^record textures=(\d+) prepare_us=(\d+) images_us=(\d+) buffers_us=(\d+) "
                         r"pass_us=(\d+) draws_us=(\d+)(?: staged=([01]))?", before, re.MULTILINE)
    phases = ("prepare_ms", "images_ms", "buffers_ms", "pass_ms", "draws_ms")
    detail = dict.fromkeys(("textures", *phases, "staged"))
    if records:
        count, *times, staged = records[-1]
        detail.update(zip(phases, (int(t) / 1000 for t in times), strict=True))
        detail.update(textures=int(count), staged=int(staged) if staged else None)
    materials = require(r"^materials catalog_us=(\d+) images_us=(\d+)", before)
    grids = re.findall(r"^pane kind=[123] paint_us=(\d+)", before, re.MULTILINE)
    pane = require(r"^pane kind=0 paint_us=(\d+)", after)
    target = require(r"^GPU target (\d+x\d+)", after)
    sample = require(r"draws (\d+) models (\d+) overlays (\d+) triangles (\d+) uploads \d+ \d+ \d+ \d+ read (\d+)", after)
    # Draw counts come from the first periodic sample, not the uploading frame.
    return dict(resolution=target[1], open_ms=float(opened[1]),
                materials_ms=(int(materials[1]) + int(materials[2])) / 1000,
                grid_paints=len(grids), grids_ms=sum(map(int, grids)) / 1000,
                first_ms=int(upload[1]) / 1000, record_ms=int(upload[2]) / 1000,
                finish_ms=int(upload[3]) / 1000, geometry_bytes=int(upload[4]),
                texture_bytes=int(upload[5]), pane_ms=int(pane[1]) / 1000,
                sample_draws=int(sample[1]), sample_model_draws=int(sample[2]),
                sample_overlays=int(sample[3]), sample_triangles=int(sample[4]),
                sample_read_bytes=int(sample[5]), **detail)


def measurements(root):
    results = json.loads((root / "results.json").read_text(encoding="utf8"))
    for name, trials in results.items():
        for index, trial in enumerate(trials):
            path = root / f"{name}-{index}.log"
            try:
                row = first_draw(path.read_text(encoding="utf8", errors="replace"))
            except ValueError as exc:
                raise ValueError(f"{path}: {exc}") from exc
            yield dict(run=root.name, scene=name, trial=index+1, sha256=trial["map_sha256"], **row)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("runs", type=Path, nargs="+")
    args = parser.parse_args()
    rows = [row for run in args.runs for row in measurements(run)]
    if not rows:
        parser.error("No completed measurements")
    with args.output.open("x", newline="", encoding="utf8") as stream:
        writer = csv.DictWriter(stream, fieldnames=rows[0].keys())
        writer.writeheader()
        writer.writerows(rows)

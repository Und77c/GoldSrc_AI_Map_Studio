"""Compare complete runs of viewport.py. Times are application repaint intervals."""
import argparse
import csv
import json
import re
from PIL import Image, ImageChops
from pathlib import Path
from statistics import median

def load_run(folder):
    data = json.loads((folder / "results.json").read_text())
    for name, runs in data.items():
        for index, run in enumerate(runs):
            text = (folder / f"{name}-{index}.log").read_text(encoding="utf8", errors="replace")
            run["open_ms"] = float(re.search(r"open_ms=(\S+)", text)[1])
            run["selection"] = re.search(r"Selected entity ids (.*)", text)[1]
            run["scene"] = re.search(r"brushes=.*", text)[0]
            run["device"] = next(line for line in text.splitlines() if "Vulkan ·" in line or "OpenGL ·" in line)
            run["resolution"] = re.search(r"(\d+x\d+) 240 repaints", text)[1]
    return data

def compare_pixels(left, right, name, repeats):
    worst = changed = above = 0
    paths = {f"{name}-{i}.png" for i in range(repeats)}
    def extras(root):
        return {p.name for p in root.glob(f"{name}-*.png-*.png")}
    if extras(left) != extras(right):
        raise ValueError(f"{name}: route screenshots differ in count or stage")
    paths |= extras(left)
    for path in sorted(paths):
        with Image.open(left/path) as a, Image.open(right/path) as b:
            if a.size != b.size:
                raise ValueError(f"{path}: screenshot dimensions changed")
            rgb = ImageChops.difference(a.convert("RGB"), b.convert("RGB"))
            r, g, b = rgb.split()
            hist = ImageChops.lighter(ImageChops.lighter(r,g),b).histogram()
            worst = max(worst, max(j for j,n in enumerate(hist) if n))
            changed = max(changed, sum(hist[1:]))
            above = max(above, sum(hist[9:]))
    return dict(images=len(paths), max_channel_error=worst,max_changed_pixels=changed,max_pixels_over8=above)

def compare(before, after):
    if before.keys() != after.keys():
        raise ValueError("Scene sets differ")
    for name, old in before.items():
        new = after[name]
        if len(old) != len(new):
            raise ValueError(f"Incomplete repetitions for {name}")
        if ("spin" in old[0]) != ("spin" in new[0]):
            raise ValueError(f"{name}: route modes differ")
        for field in ("device","scene","resolution","map_sha256"):
            if len({r[field] for r in old + new}) != 1:
                raise ValueError(f"{name}: mismatched {field}")
        row = dict(name=name, repeats=len(new), scene=old[0]["scene"], resolution=old[0]["resolution"],
                   device=old[0]["device"], sha256=old[0]["map_sha256"],
                   same_image=len({r["png_sha256"] for r in old + new}) == 1,
                   same_selection=len({r["selection"] for r in old + new}) == 1)
        for label, runs in (("before",old),("after",new)):
            row[label+"_open_ms"] = median(r["open_ms"] for r in runs)
            stages = ("fixed","turn","click") + (("spin","forward","climb") if "spin" in old[0] else ())
            for stage in stages:
                if len({r[stage]["n"] for r in old+new}) != 1:
                    raise ValueError(f"{name}: unequal number of samples in {stage}")
                for key in runs[0][stage]:
                    if stage == "click" and key not in ("n","p50","p95","p99","max"):
                        continue
                    row[f"{label}_{stage}_{key}"] = median(r[stage][key] for r in runs)
        row["turn_change_pct"] = 100*(row["after_turn_fps"]/row["before_turn_fps"]-1)
        yield row

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for arg in ("before","after","output"):
        parser.add_argument(arg,type=Path)
    args = parser.parse_args()
    rows = list(compare(load_run(args.before),load_run(args.after)))
    for row in rows:
        row.update(compare_pixels(args.before,args.after,row["name"],row["repeats"]))
    with args.output.open("x",newline="",encoding="utf-8-sig") as f:
        writer = csv.DictWriter(f, fieldnames=rows[0].keys())
        writer.writeheader()
        writer.writerows(rows)
    for row in rows:
        print(row["name"],round(row["turn_change_pct"],1),row["same_image"],row["same_selection"])

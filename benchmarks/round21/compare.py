"""Check the Windows MapMotion runs and summarize the two versions separately."""
import csv
import math
import statistics
import sys
from pathlib import Path


def read_run(root, tag, brushes, eye):
    log = (root / (tag + ".log")).read_text(encoding="utf-8", errors="replace")
    device = [line for line in log.splitlines() if "Vulkan" in line and "1004x647" in line]
    if (len(device) != 2 or "F5" not in device[1] or "[  PASSED  ] 1 test." not in log
            or f"brushes={brushes} omitted=0" not in log or (eye and f"eye={eye}" not in log)
            or "r12frame " in log):
        raise ValueError(f"{tag}: check device, size, scene, trace or test result")
    data, images = {}, {}
    with (root / (tag + ".csv")).open(newline="") as f:
        for row in csv.DictReader(f):
            phase, i = row["phase"], int(row["index"])
            if row["hash"]:
                images[phase, i] = row["hash"]
            else:
                value = float(row["ms"])
                if not math.isfinite(value) or value < 0:
                    raise ValueError(f"{tag}: invalid timing")
                data.setdefault(phase, {})[i] = value
    if eye:
        expected = {("image", i) for i in range(0, 256, 16)}
        expected.update(("f5image", i) for i in range(0, 256, 8))
        if images.keys() != expected:
            raise ValueError(f"{tag}: missing image")
        for phase, start, n in (("draw", 0, 256), ("click", 0, 48), ("enter", 0, 1),
                                ("cold", 0, 128), ("warm", 128, 128)):
            if set(data[phase]) != set(range(start, start+n)):
                raise ValueError(f"{tag}: incomplete {phase}")
        data["cold0"] = {0: data["cold"][0]}
        data["warm0"] = {0: data["warm"][128]}
    return data, images


def summarize(values):
    ordered = sorted(values)
    n = len(ordered)
    return [n, round(statistics.median(ordered), 4), ordered[math.ceil(.95*n)-1],
            ordered[-1], sum(x > 1000/60 for x in ordered)]


def trace(root, version, scene):
    reef = scene == "Reef"
    prefix = "reefTrace" if reef else "trace"
    eye = "884,-2063.5,1472" if reef else "808,-2082,1482"
    log = (root / (prefix + version.capitalize() + ".log")).read_text(encoding="utf-8", errors="replace")
    frames = []
    creates = vertices = 0
    brushes = None
    for line in log.splitlines():
        if line.startswith("r12resource ") and " texture " in line:
            creates += 1
        elif line.startswith("r12resource ") and " vertices " in line:
            vertices += 1
        elif line.startswith("r12cpu "):
            brushes = int(line.split()[1].split("=")[1])
        elif line.startswith("r12frame "):
            fields = line.split()
            frames.append([int(fields[7]), int(fields[8]), creates, vertices, brushes, float(fields[10])])
            creates = vertices = 0
            brushes = None
        elif line == "eye=" + eye:
            frames = frames[-1:]  # Keep the F5 entry paint.
    # Each circle includes 128 steps and 16 additional screenshot paints.
    if len(frames) != 289 or "[  PASSED  ] 1 test." not in log:
        raise ValueError(f"Incomplete {scene} trace")
    phases = [("enter", 0, 1), ("cold0", 1, 1), ("cold", 1, 144),
              ("warm0", 145, 1), ("warm", 145, 144)]
    if reef:
        phases.append(("cold124", 1 + 124 + math.ceil(124/8), 1))
    for phase, start, n in phases:
        yield [scene, version, phase, n, *(round(sum(col), 3) for col in zip(*frames[start:start+n]))]


def compare(root, out):
    summary = [["scene", "phase", "version", "n", "median_ms", "p95_ms", "max_ms", "over_60hz"]]
    steps = [["scene", "phase", "step", "old1_ms", "new1_ms", "new2_ms", "old2_ms"]]
    for scene, prefix, brushes, eye in (("Abyss_mdl", "", 38802, "808,-2082,1482"),
                                        ("Reef", "reef", 6234, "884,-2063.5,1472"),
                                        ("Reef-live", "live", 6234, None)):
        runs = []
        for tag in ("old1", "new1", "new2", "old2"):
            data, hashes = read_run(root, prefix + (tag.capitalize() if prefix else tag), brushes, eye)
            if eye and runs and hashes != reference:
                raise ValueError(f"{scene} {tag}: image changed")
            if not runs:
                reference = hashes
            runs.append(data)
        if eye:
            for phase, offset in (("cold", 0), ("warm", 128)):
                for step in range(128):
                    steps.append([scene, phase, step, *(r[phase][step+offset] for r in runs)])
            phases = ("enter", "cold0", "cold", "warm0", "warm", "draw", "wire", "click")
        else:
            phases = ("moving", "flight")
        for phase in phases:
            for version, pair in (("old", (0, 3)), ("new", (1, 2))):
                values = [x for i in pair for x in runs[i][phase].values()]
                summary.append([scene, phase, version, *summarize(values)])
    diagnostic = [["scene", "version", "phase", "paints", "geometry_bytes", "texture_bytes",
                   "texture_creates", "vertex_creates", "brushes_us", "record_ms"]]
    for scene in ("Abyss_mdl", "Reef"):
        for version in ("old", "new"):
            diagnostic.extend(trace(root, version, scene))
    out.mkdir(exist_ok=True, parents=True)
    for name, rows in (("summary", summary), ("steps", steps), ("diagnostic", diagnostic)):
        with (out / (name + ".csv")).open("w", newline="") as f:
            csv.writer(f, lineterminator="\n").writerows(rows)


if __name__ == "__main__":
    compare(Path(sys.argv[1]), Path(sys.argv[2]))

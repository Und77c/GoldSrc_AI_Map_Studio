"""Compare saved RGB frames. Run after analyze.py and the fixed-phase captures."""
import csv
from pathlib import Path
from PIL import Image, ImageChops, ImageFilter

root = Path("build_qa/round11")
out = Path(__file__).parent


def compare(label, before, after, top=0):
    def read(file):
        with Image.open(file) as pic:
            assert pic.size == (1920, 1080)
            return pic.convert("RGB").crop((0, top, 1920, 1080))

    diff = ImageChops.difference(read(before), read(after))
    r, g, b = diff.split()
    hist = ImageChops.lighter(r, ImageChops.lighter(g, b)).histogram()
    return [label, top, sum(hist), sum(hist[1:]), sum(hist[2:]), sum(hist[6:]),
            max(i for i, count in enumerate(hist) if count)]


def wire_coverage(backend):
    # This fixture has a single wire color and three solid marker colors.
    path = f"{backend}-3.png"
    with Image.open(root / "priorimages" / path) as old, Image.open(root / "images" / path) as new:
        def lines(image):
            return image.getchannel("G").point(lambda g: 255 if g == 197 else 0)

        before, after = lines(old), lines(new)
        rows = []
        for a, b, target in ((before, after, new), (after, before, old)):
            far = ImageChops.subtract(a, b.filter(ImageFilter.MaxFilter(3)))
            hist = target.getchannel("G").histogram(far)
            rows.extend([a.histogram()[255], far.histogram()[255], hist[34]])
        return [backend, *rows]


def main():
    with (out / "coverage.csv").open("w", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["backend", "old_line_pixels", "far_from_new", "on_new_background",
                         "new_line_pixels", "far_from_old", "on_old_background"])
        for api in ("vk", "gl"):
            writer.writerow(wire_coverage(api))
    rows = []
    for backend in ("vk", "gl"):
        for style in range(4):
            label = f"{backend}-{style}"
            name = label + ".png"
            current = root / "images" / name
            rows.append(compare("reference-" + label, root / "images" / (label + "-reference.png"), current))
            rows.append(compare("before-" + label, root / "priorimages" / name, current))
    files = [root / f"{g}6control_Abyss_static_move_30" / "camera.png" for g in ("bf", "vk")]
    if all(file.exists() for file in files):
        for top in (0, 48):
            rows.append(compare("static-desktop", *files, top))
    with (out / "pixels.csv").open("w", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["pair", "skip_top", "pixels", "different", "over1", "over5", "max_delta"])
        writer.writerows(rows)


if __name__ == "__main__":
    main()

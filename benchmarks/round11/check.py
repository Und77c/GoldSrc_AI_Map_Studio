"""Check the captured fixture, viewport and backend evidence in the QA directory."""
import csv
import hashlib
import sys
from pathlib import Path

from PIL import Image, ImageChops

out = Path(__file__).parent
root = Path("build_qa/round11")


def rows(name):
    with (out / name).open(encoding="utf-8-sig", newline="") as stream:
        return list(csv.DictReader(stream))


def check_materials():
    for item in rows("fixtures.csv"):
        for path in (root / "turbine", root.parent / "prism-lagoon-1216/turbine"):
            content = (path / item["file"]).read_bytes()
            assert len(content) == int(item["bytes"])
            assert hashlib.sha256(content).hexdigest().lower() == item["sha256"].lower()


def check_modes():
    # These colors identify the four menu choices in the synthetic reference view.
    signatures = {0: (128, 109, 60), 4: (100, 100, 100), 5: (146, 19, 146), 6: (193, 164, 91)}
    scenes = sorted({item["scene"] for item in rows("render.csv")})
    assert len(scenes) == 9
    screenshots = []
    for scene in scenes:
        for mode, color in signatures.items():
            if scene == "Abyss":
                folder = root / f"ja{mode}a_Abyss_move_30"
                name = "camera.png"
            else:
                trials = list(root.glob(f"ja6fixture_{scene}_fixture_30*/complete"))
                assert len(trials) == 1, scene
                folder = trials[0].parent
                name = f"mode{mode}.png"
            file = folder / name
            with Image.open(file) as image:
                assert image.size == (1920, 1080)
                counts = image.getcolors(1920 * 1080)
                matched = next((n for n, rgb in counts if rgb == color), 0)
                assert matched >= 1000, file
            screenshots.append([scene, mode, file.relative_to(root).as_posix(), matched,
                                hashlib.sha256(file.read_bytes()).hexdigest()])
    with (out / "jack_screens.csv").open("w", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["scene", "mode", "file", "signature_pixels", "sha256"])
        writer.writerows(screenshots)


def check_results():
    primary = rows("comparison.csv")
    assert len(primary) == 14 and all(int(r["runs"]) == 3 for r in primary)
    assert len(rows("render.csv")) == 72
    for item in rows("measurements.csv"):
        group = item["group"]
        if group in ("vk4", "gl4"):
            assert int(item["lines"]) > 0
            log = (root / item["tag"] / "launch.log").read_text(errors="replace")
            assert any("style 3 lines " in line and "1920, 1080" in line and
                       ("Vulkan" if group == "vk4" else "OpenGL") in line for line in log.splitlines())
        if group.startswith("vk"):
            assert int(item["directFallback"]) == int(item["readBytes"]) == 0, item["tag"]


def reef_counts(folder):
    """Replay the same strip at three pixel thresholds, with independent references."""
    previous = dict.fromkeys((1, 60, 120))
    counts = dict.fromkeys(previous, 0)
    with (folder / 'display.csv').open() as f, (folder / 'display.csv.bgra').open('rb') as raw:
        for row in csv.DictReader(f):
            t = float(row['present_ms'])
            frame = Image.frombytes('RGB', (600, 4), raw.read(9600), 'raw', 'BGRX')
            for limit, old in previous.items():
                if old is not None:
                    r, g, b = ImageChops.difference(frame, old).split()
                    histogram = ImageChops.lighter(ImageChops.lighter(r, g), b).histogram()
                    if sum(histogram[5:]) < limit:
                        continue
                    if 750 <= t < 30750:
                        counts[limit] += 1
                previous[limit] = frame
        assert not raw.read(1), folder
    return counts


def check_secondary():
    from secondary import plan, label
    runs = rows('secondary_runs.csv')
    pooled = rows('secondary_comparison.csv')
    expected = {(s, g, label(s, g, i)) for s, g, i in plan()}
    assert len(runs) == len(expected) == 192
    assert len(pooled) == len({(r['scene'], r['group']) for r in pooled}) == 64
    diagnostics = []
    for row in runs:
        tag = row['tag']
        expected.remove((row['scene'], row['group'], tag.split('_retry')[0]))
        assert row['seconds'] == '30' and row['task'] == 'move' and row['missed'] == '0', tag
        assert row['changes'] != '0' and (root / tag / 'complete').is_file(), tag
        if row['group'].startswith('vk'):
            assert all(row[k] == '0' for k in ('directFallback', 'brushBytes', 'textureBytes', 'readBytes')), tag
            if row['group'] == 'vk4':
                assert int(row['lines']) > 0, tag
        if row['scene'] == 'Reef' and row['group'][2] in '45':
            counts = reef_counts(root / tag)
            assert counts[120] == int(row['changes']), tag
            diagnostics.append([tag, *counts.values()])
    for row in pooled:
        group = [r for r in runs if r['scene'] == row['scene'] and r['group'] == row['group']]
        assert len(group) == int(row['runs']) == 3 and row['seconds'] == '90'
        changes = sum(int(r['changes']) for r in group)
        assert int(row['changes']) == changes and float(row['updates_s']) == round(changes / 90, 3)
        assert int(row['intervals']) == changes - len(group)
    assert len(diagnostics) == 12 and not expected
    with (out / 'reef_thresholds.csv').open('w', newline='') as f:
        writer = csv.writer(f)
        writer.writerow(['tag', 'changes_1px', 'changes_60px', 'changes_120px'])
        writer.writerows(diagnostics)


if __name__ == "__main__":
    check_materials()
    check_results()
    check_modes()
    print("Fixture hashes, desktop trials and 36 J.A.C.K. screenshots verified.")
    if '--secondary' in sys.argv:
        check_secondary()
        print("192 movement trials, 64 groups and 12 Reef threshold checks verified.")

"""Resume the secondary 1080p matrix, retaining only verified movement runs."""
import csv
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

from matrix import root, here

SCENES = ('Reef', 'Surge', 'Shelf', 'Drop', 'Abyss_static', 'Abyss_empty', 'Abyss_mdl', 'Abyss_spr')
MODES = {6: 1, 4: 3, 5: 2, 0: 0}
BACKENDS = ('vk', 'ja')
COMPARISONS = len(SCENES) * len(MODES) * len(BACKENDS)
RUNS = COMPARISONS * 3
COLORS = {0: (128, 109, 60), 4: (100, 100, 100), 5: (146, 19, 146), 6: (193, 164, 91)}


def plan(backends=BACKENDS):
    groups = [f'{api}{mode}' for mode in MODES for api in backends]
    for i in range(3):
        for scene in SCENES:
            for group in groups[::(-1 if i == 1 else 1)]:
                yield scene, group, i


def timing(events, frames, delta):
    if len(events) != 3600 or not frames:
        return 'incomplete capture'
    for i, e in enumerate(events):
        if int(e['i']) != i or int(e['step']) != (delta if i % 80 < 40 else -delta):
            return 'wrong input path'
        if not abs(float(e['time_ms']) - (750 + i * 1000 / 120)) <= 1000 / 120:
            return 'input timing'
    if float(frames[0]['present_ms']) > 750 or float(frames[-1]['present_ms']) < 30750:
        return 'capture window'
    if any(int(f['accumulated']) > 1 for f in frames if 750 <= float(f['present_ms']) < 30750):
        return 'missed frames'
    return ''


def validate(folder, scene, group):
    if not (folder/'complete').is_file():
        return 'no completion marker'
    api, mode = group[:2], int(group[2])
    opts = json.loads((folder/'parameters.json').read_text())
    expected = dict(scene=scene, mode=mode, task='move', seconds=30, warm=10, fov=73,
                    kind='jack' if api == 'ja' else 'gams', direct=int(api == 'vk'),
                    api='opengl' if api == 'gl' else 'vulkan')
    if any(opts.get(k) != v for k, v in expected.items()):
        return 'parameters'
    with (folder/'events.csv').open() as f, (folder/'display.csv').open() as g:
        events, frames = list(csv.DictReader(f)), list(csv.DictReader(g))
    problem = timing(events, frames, 4 if api == 'ja' else 10)
    if problem:
        return problem
    if (folder/'display.csv.bgra').stat().st_size != 9600 * len(frames):
        return 'pixel data length'
    if api == 'ja':
        from PIL import Image
        with (folder/'proof.csv.bgra').open('rb') as f:
            image = Image.frombytes('RGB', (1920, 1080), f.read(1920*1080*4), 'raw', 'BGRX')
        if not any(rgb == COLORS[mode] and n >= 1000 for n, rgb in image.getcolors(1920*1080)):
            return 'J.A.C.K. mode signature'
    else:
        log = (folder/'launch.log').read_text(errors='replace')
        device = 'Vulkan' if api == 'vk' else 'OpenGL'
        if f'mode={mode} ' not in log or '[  PASSED  ] 1 test.' not in log:
            return 'test mode or exit'
        samples = [line for line in log.splitlines() if device in line and '1920, 1080' in line
                   and f' style {MODES[mode]} lines ' in line]
        if not samples or (mode == 4 and ' lines 0 ' in samples[-1]):
            return 'renderer or style'
        if api == 'vk' and (' read 0 ' not in samples[-1] or 'fallback 0' not in log
                            or 'Vulkan presentation 1' not in log):
            return 'direct presentation'
    return ''


def label(scene, group, index):
    suffix = 'control' if group == 'vk6' and index == 0 else str(index)
    return f'{group}{suffix}_{scene}_move_30'


def accepted(scene, group, index):
    tag = label(scene, group, index)
    for folder in sorted(root.glob(tag+'*')):
        if folder.name != tag and not folder.name.startswith(tag+'_retry'):
            continue
        if not validate(folder, scene, group):
            return folder
    return None


def summarize_verified():
    import analyze
    results = []
    groups = {}
    for scene, group, i in plan():
        folder = accepted(scene, group, i)
        if not folder:
            print('Missing', label(scene, group, i))
            continue
        row, gaps = analyze.record(folder)
        results.append(row)
        groups.setdefault((scene, group), []).append((row, gaps))
    analyze.save('secondary_runs.csv', results)
    pooled = []
    for (scene, group), items in groups.items():
        if len(items) != 3:
            continue
        gaps = [t for _, intervals in items for t in intervals]
        changes = sum(r['changes'] for r, _ in items)
        pooled.append(dict(scene=scene, group=group, runs=len(items),
                           **analyze.summarize(gaps, changes, 90)))
    analyze.save('secondary_comparison.csv', pooled)
    print(len(results), 'verified runs,', len(pooled), 'complete comparisons')
    if len(results) != RUNS or len(pooled) != COMPARISONS:
        raise SystemExit(1)


def run():
    import msvcrt
    import win32api
    import check
    lock = (root/'secondary.lock').open('a+b')
    msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
    check.check_materials()
    os.environ['ROUND11_IDLE_ONLY'] = '1'
    for number, (scene, group, index) in enumerate(plan(), 1):
        if accepted(scene, group, index):
            continue
        for _ in range(2):
            screen = win32api.EnumDisplaySettings(None, -1)
            if ((screen.PelsWidth, screen.PelsHeight, screen.DisplayFrequency) != (1920, 1080, 120)
                    or (win32api.GetTickCount()-win32api.GetLastInputInfo()) % 2**32 < 30000
                    or (root/'secondary.stop').exists() or shutil.disk_usage(root).free < 4*1024**3):
                print('Paused. Check desktop availability, stop file and free space.')
                return
            tag = label(scene, group, index)
            base = tag
            retry = 0
            while (root/tag).exists():
                retry += 1
                tag = f'{base}_retry{retry}'
            print(number, tag, flush=True)
            cmd = [sys.executable, '-B', here/'replay.py', root, tag,
                   'jack' if group.startswith('ja') else 'gams',
                   '--api', 'opengl' if group.startswith('gl') else 'vulkan',
                   '--mode', group[2], '--scene', scene, '--warm', '10', '--seconds', '30',
                   '--gpu', '--snapshots', '--direct', str(int(group.startswith('vk'))),
                   '--exe', 'clean/gams_ui_tests.exe']
            if subprocess.run(cmd).returncode:
                print('Paused after interrupted trial', tag, flush=True)
                return
            error = validate(root/tag, scene, group)
            if not error:
                print('Verified', tag, flush=True)
                break
            print('Excluded', tag, error, flush=True)
    print('Pass finished. Verify complete coverage before reporting.')


if __name__ == '__main__':
    if sys.argv[1:] == ['--run']:
        run()
    elif sys.argv[1:] == ['--summarize']:
        summarize_verified()
    else:
        print(sum(bool(accepted(*key)) for key in plan()), 'of', RUNS, 'verified')

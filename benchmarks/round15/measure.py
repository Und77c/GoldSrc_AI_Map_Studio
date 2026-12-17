from pathlib import Path
import os
import sys
import subprocess
import time
import argparse

from win32gui import WindowFromPoint
from win32process import GetWindowThreadProcessId

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root/'benchmarks/round14'))
from monitor import monitor


def desktop(proc, qa, name):
    try:
        proc.wait(timeout=6)
        raise RuntimeError("Renderer stopped during warm-up")
    except subprocess.TimeoutExpired:
        pass

    def visible():
        return all(GetWindowThreadProcessId(WindowFromPoint((x, y)))[1] == proc.pid
                   for x in range(650, 1260, 20) for y in (540, 543))

    if not visible():
        raise RuntimeError("Sample strip is covered")
    meter = qa.parent/'round12/display_clock.exe'
    with subprocess.Popen([meter, '540', '399', '840', '284', '36', qa/(name+'.desktop.csv')]) as sample:
        while sample.poll() is None:
            if not visible():
                sample.terminate()
                raise RuntimeError("Discard covered desktop sample")
            time.sleep(.1)
        if sample.wait():
            raise RuntimeError("Desktop sampler failed")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('name')
    parser.add_argument('seconds', type=int)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--direct', action='store_true')
    mode.add_argument('--desktop', action='store_true')
    opt = parser.parse_args()
    qa = root/'build_qa/round15'
    qa.mkdir(parents=True, exist_ok=True)
    if opt.desktop and opt.seconds < 45:
        parser.error('Desktop measurement needs at least 45 seconds')
    env = dict(os.environ, QT_QPA_PLATFORM='windows', QT_FORCE_STDERR_LOGGING='1',
               QT_PLUGIN_PATH=str(root/'.deps/plugins'),
               GAMS_ENDURANCE_ASSETS=str(qa.parent/'round14/assets'), GAMS_ENDURANCE_SECONDS=str(opt.seconds))
    for key in ('GAMS_ENDURANCE_CYCLES', 'GAMS_ENDURANCE_DIRECT', 'GAMS_ENDURANCE_COMPARE', 'GAMS_PRESENT_TRACE'):
        env.pop(key, None)
    if opt.direct or opt.desktop:
        env['GAMS_ENDURANCE_DIRECT'] = '1'
    with (qa/f'{opt.name}.log').open('xb') as log:
        with subprocess.Popen([opt.exe, '--gtest_filter=ViewPerformance.VulkanAnimatedEndurance'],
                              env=env, stdout=log, stderr=subprocess.STDOUT) as proc:
            if opt.desktop:
                desktop(proc, qa, opt.name)
            else:
                with (qa/f'{opt.name}.memory.csv').open('x', newline='') as data:
                    monitor(proc, data)
            raise SystemExit(proc.wait())


if __name__ == '__main__':
    main()

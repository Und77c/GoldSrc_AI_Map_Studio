"""Alternating model picks and a separate navigation pass on the native Windows QA desktop."""
import argparse
import csv
import os
from pathlib import Path
import subprocess as sp
import sys
import time

import win32api as api
import win32con as c
import win32gui as gui

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'round11'))
import replay as r

qa = Path('build_qa/round20').resolve()
interval = .137
targets = (758, 1162)


def fixture():
    # Keep the middle strip free of any geometry behind the two front rotors.
    folder = qa/'fans'
    folder.mkdir(exist_ok=True)
    points = [(240, 40, 28), (240, -40, 28)]
    for i in range(254):
        x = 960 + (i//32)*96
        y = (1 if i%2 else -1)*(int(.32*(x+16)) + (i//2%16)*24)
        points.append((x, y, (i//32-4)*80+28))
    scene = '{"classname" "worldspawn"}\n' + ''.join(
        f'{{"classname" "cycler" "origin" "{x} {y} {z}" "angles" "0 180 0" "model" "fan.mdl"}}\n'
        for x,y,z in points)
    for name, data in [('fan.mdl',Path('tests/fixtures/mdl/workshop_fan.mdl').read_bytes()),
                       ('wire.map',scene.encode())]:
        path = folder/name
        if not path.exists():
            with path.open('xb') as stream:
                stream.write(data)
        if path.read_bytes() != data:
            raise ValueError(f'fixture mismatch {name}')
    return folder/'wire.map'


def run(label, exe, count):
    r.p = qa
    r.guarded = True
    r.last_input = api.GetLastInputInfo()
    r.check_idle()
    mode = api.EnumDisplaySettings(None, -1)
    if (mode.PelsWidth, mode.PelsHeight, mode.DisplayFrequency) != (1920,1080,120):
        raise RuntimeError('requires native 1080p 120 Hz')
    r.args = argparse.Namespace(exe=exe)
    r.out = qa/label
    r.out.mkdir()
    env = {k:v for k,v in os.environ.items() if not k.startswith('GAMS_')}
    env.update(QT_QPA_PLATFORM='windows', QT_WIDGETS_RHI='0', QT_FORCE_STDERR_LOGGING='1',
               GAMS_SYNTHETIC_VIEW_BENCHMARK=str(fixture()), GAMS_BENCH_ANIM='0',
               GAMS_INTERACTION_TRACE='1', GAMS_BENCH_MODE='4', GAMS_BENCH_NATIVE='1',
               GAMS_BENCH_MAP='1', GAMS_BENCH_DIRECT='0', GAMS_BENCH_STATIC='1',
               GAMS_BENCH_FOV='73', GAMS_BENCH_EXTERNAL_MS=str(6500+round(count*interval*1000)))
    with (r.out/'launch.log').open('wb') as log:
        r.app = sp.Popen([qa/'bin'/exe,'--gtest_filter=EditorLayoutTest.FixedCameraViewportBenchmark'],
                          stdout=log, stderr=sp.STDOUT, env=env)
        try:
            k = r.ready_gams()

            def wait(due):
                while time.perf_counter() < due:
                    r.active(k)
                    time.sleep(min(.025,max(0,due-time.perf_counter())))
                r.active(k)

            wait(time.perf_counter()+.8)
            meter = sp.Popen([qa/'display_clock.exe','550','397','820','300',
                              str(1.2+count*interval),r.out/'display.csv'],stderr=sp.PIPE)
            try:
                clock = float(meter.stderr.readline().split()[-1])
                if abs(clock-time.perf_counter())>.05:
                    raise ValueError('capture clock mismatch')
                (r.out/'clock.txt').write_text(str(clock))
                with (r.out/'events.csv').open('w', newline='') as stream:
                    writer = csv.writer(stream)
                    writer.writerow(['i','x','start','returned'])
                    for i in range(count):
                        x = targets[i%2]
                        wait(clock+.75+i*interval)
                        start = time.perf_counter()
                        gui.SendMessage(k,c.WM_LBUTTONDOWN,c.MK_LBUTTON,540<<16|x)
                        gui.SendMessage(k,c.WM_LBUTTONUP,0,540<<16|x)
                        writer.writerow([i,x,start,time.perf_counter()])
                if meter.wait(timeout=4):
                    raise RuntimeError('DXGI failed')
            finally:
                if meter.poll() is None:
                    meter.terminate()
                    meter.wait()
            # Keep navigation cadence independent of the click rate and desktop sampler.
            first = time.perf_counter()+.1
            for i in range(180):
                wait(first+i*.010)
                wheel = 120 if i%4<2 else -120
                gui.PostMessage(k,c.WM_MOUSEWHEEL,(wheel&65535)<<16,540<<16|960)
            (r.out/'nav.txt').write_text(str(first))
            if r.app.wait(timeout=12):
                raise RuntimeError('GoogleTest failed')
            r.check_idle()
        finally:
            if r.app.poll() is None:
                r.close_app()
    print(label, 'captured', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('label')
    parser.add_argument('exe', choices=['before.exe','gams_ui_tests.exe'])
    parser.add_argument('--count',type=int,default=60)
    args = parser.parse_args()
    if not args.label.isalnum():
        parser.error('use a fresh alphanumeric label')
    run(args.label,args.exe,args.count)

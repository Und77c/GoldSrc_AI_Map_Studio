"""Guarded 1080p input and DXGI capture for the two reference brushes."""
import argparse
import csv
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import time
import win32api as api
import win32con as c
import win32gui as gui
from measure import accepted

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'round11'))
import replay as r

root = Path('build_qa/round12').resolve()


def fixture():
    data = (root/'turbine/Abyss.map').read_bytes()
    pos = data.index(b'{', 1)
    box = data[pos:data.index(b'}', pos)+1]
    def target(y):
        return (box.replace(b'-256 ', b'48 ').replace(b'3968 ', b'56 ')
                .replace(b'-3296 ', str(y-5).encode()+b' ').replace(b'3296 ', str(y+5).encode()+b' ')
                .replace(b'-96 ', b'58 ').replace(b'-72 ', b'70 ')) + b'\n'
    path = root/'turbine/Pick.map'
    output = data[:pos]+target(11)+target(-11)+data[pos:]
    if not path.exists():
        path.write_bytes(output)
    if path.read_bytes() != output:
        raise ValueError('fixture mismatch')
    return path


def idle():
    mode = api.EnumDisplaySettings(None, -1)
    return ((api.GetTickCount()-api.GetLastInputInfo()) % 2**32 >= 30000 and
            (mode.PelsWidth,mode.PelsHeight,mode.DisplayFrequency)==(1920,1080,120)
            and not (root/'secondary.stop').exists())


def run(label, engine, direct, count):
    r.p = root
    if not idle():
        raise InterruptedError('desktop busy')
    r.guarded = True
    r.last_input = api.GetLastInputInfo()
    r.out = root/label
    r.out.mkdir()
    r.args = argparse.Namespace(exe=engine)
    env = {k:v for k,v in os.environ.items() if not k.startswith('GAMS_')}
    env.update(QT_QPA_PLATFORM='windows',QT_WIDGETS_RHI='0',QT_FORCE_STDERR_LOGGING='1',
               GAMS_SYNTHETIC_VIEW_BENCHMARK=str(fixture()),GAMS_BENCH_ANIM='1',
               GAMS_VIEW_TRACE='1', GAMS_INTERACTION_TRACE='1',GAMS_BENCH_MODE='6',
               GAMS_BENCH_RENDERER='vulkan',GAMS_BENCH_NATIVE='1',GAMS_BENCH_MAP='1',
               GAMS_BENCH_STATIC='1',GAMS_BENCH_FOV='73',
               GAMS_BENCH_EXTERNAL_MS=str(15000+count*1000))
    if direct != 'default':
        env['GAMS_BENCH_DIRECT'] = direct
    if label.startswith('probe'):
        env['GAMS_LOAD_TRACE']='1'
    (r.out/'parameters.json').write_text(json.dumps(dict(engine=engine,direct=direct,count=count)))
    with (r.out/'launch.log').open('wb') as log:
        folder='verify' if label.startswith('probe') else 'clean'
        r.app = sp.Popen([root/folder/engine,'--gtest_filter=EditorLayoutTest.FixedCameraViewportBenchmark'],
                         stdout=log,stderr=sp.STDOUT,env=env)
        try:
            k = r.ready_gams()
            for _ in range(100):
                r.active(k)
                time.sleep(.1)
            meter = sp.Popen([root/'display_clock.exe','550','360','820','360',str(count+2),
                              r.out/'display.csv'], stderr=sp.PIPE)
            try:
                clock = float(meter.stderr.readline().split()[-1])
                if abs(time.perf_counter()-clock) > .05:
                    raise ValueError('capture clock')
                (r.out/'clock.txt').write_text(str(clock))
                def wait(t):
                    while time.perf_counter() < t:
                        r.active(k)
                        time.sleep(min(.04,max(0,t-time.perf_counter())))
                    r.active(k)
                with (r.out/'events.csv').open('w',newline='') as stream:
                    wr = csv.writer(stream)
                    wr.writerow(['i','expected','x','y','start','returned'])
                    for i in range(count):
                        x,y = (738,501) if i%2==0 else (1182,501)
                        due = clock+.75+i
                        wait(due)
                        start = time.perf_counter()
                        gui.SendMessage(k,c.WM_LBUTTONDOWN,c.MK_LBUTTON,y<<16|x)
                        gui.SendMessage(k,c.WM_LBUTTONUP,0,y<<16|x)
                        returned = time.perf_counter()
                        wr.writerow([i,i%2,x,y,start,returned])
                wait(clock+count+1)
                if meter.wait(timeout=4):
                    raise RuntimeError('capture failed')
            finally:
                if meter.poll() is None:
                    meter.terminate()
                    meter.wait()
            rc = r.app.wait(timeout=15)
        finally:
            if r.app.poll() is None:
                r.close_app()
    r.check_idle()
    log = (r.out/'launch.log').read_bytes()
    if b'GPU target 1920x1080' not in log or b'Vulkan' not in log or b'external paints' not in log:
        raise ValueError('invalid target')
    # The existing direct benchmark asserts zero fallbacks. Keep the original
    # failed assertion as baseline evidence, never count this as a passing test.
    if rc and not (engine=='before.exe' and direct=='1' and b'counter.fallback' in log):
        raise RuntimeError('test failed')
    (r.out/'complete').write_text(f'process exit {rc}')
    print(label,'captured',flush=True)


def wait_idle():
    while not idle():
        if (root/'secondary.stop').exists():
            raise InterruptedError('stopped')
        time.sleep(5)


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('prefix')
    parser.add_argument('--before',action='store_true')
    parser.add_argument('--count',type=int,default=100)
    parser.add_argument('--rounds',type=int,default=3)
    parser.add_argument('--modes',nargs='+',choices=['default','1','0'],default=['default','1','0'])
    args = parser.parse_args()
    if not args.prefix.isalnum():
        raise ValueError('use alphanumeric prefix')
    for i in range(args.rounds):
        for mode in args.modes[::(-1 if i==1 else 1)]:
            label = f'{args.prefix}_{mode}_{i}'
            engine='before.exe' if args.before else 'gams_ui_tests.exe'
            attempts=0
            while True:
                rows=accepted(label,args.count,engine,mode)
                if rows:
                    print(label,'paired',sum(v['status']=='paired' for v in rows),flush=True)
                    break
                if attempts>=3:
                    raise RuntimeError(f'needs diagnosis: {label}')
                wait_idle()
                target=label
                n=0
                while (root/target).exists():
                    n+=1
                    target=f'{label}_try{n}'
                try:
                    run(target,engine,mode,args.count)
                    attempts+=1
                except InterruptedError:
                    print('interrupted',target,flush=True)

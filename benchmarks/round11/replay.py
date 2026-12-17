"""Run one side of the 1080p desktop comparison on an isolated Windows QA desktop."""
import argparse
import csv
import ctypes
import json
import os
from pathlib import Path
import re
import subprocess as sp
import time
import psutil
import win32api as api
import win32con as c
import win32gui as g
import win32process as wp


def check_idle():
    if guarded and (api.GetLastInputInfo() != last_input or (p/'secondary.stop').exists()):
        raise InterruptedError('Desktop in use or secondary.stop present')


def windows():
    a = []

    def check(h, _):
        if wp.GetWindowThreadProcessId(h)[1] == app.pid and g.IsWindowVisible(h):
            a.append(h)
    g.EnumWindows(check, None)
    return a


def views(main):
    a = []

    def check(k, _):
        if g.GetClassName(k) == 'QGLWidget' and g.IsWindowVisible(k):
            a.append(k)
    g.EnumChildWindows(main, check, None)
    return sorted(a, key=lambda k: g.GetClientRect(k)[2] * g.GetClientRect(k)[3], reverse=True)


def activate_qa(h):
    check_idle()
    if wp.GetWindowThreadProcessId(h)[1] != app.pid: raise RuntimeError('unexpected PID')
    if wp.GetWindowThreadProcessId(g.GetForegroundWindow())[1] == app.pid: return
    # Bring only the isolated QA window forward, without keystrokes.
    user=ctypes.windll.user32
    owner=wp.GetWindowThreadProcessId(g.GetForegroundWindow())[0]
    me=api.GetCurrentThreadId()
    linked=user.AttachThreadInput(me,owner,True)
    try:
        g.BringWindowToTop(h)
        user.SetForegroundWindow(h)
    finally:
        if linked: user.AttachThreadInput(me,owner,False)
    time.sleep(.35)

def wait_jack():
    for i in range(280):
        time.sleep(0.2)
        for h in windows():
            if src.name in g.GetWindowText(h) and views(h):
                time.sleep(3.0)
                activate_qa(h)
                return h
        if i == 36:
            print([(g.GetWindowText(h), g.GetWindowRect(h)) for h in windows()], flush=True)
    raise ValueError('No QA map window')


def close_app():
    for h in windows():
        g.PostMessage(h, c.WM_CLOSE, 0, 0)
    try:
        app.wait(timeout=5)
    except sp.TimeoutExpired:
        app.terminate()
        app.wait(timeout=3)


def start_jack():
    prefs=p/'Editor/profiles/Administrator/VDKSettings.ini'
    import re
    t=re.sub(r'AnimateModels=(true|false)','AnimateModels='+str(animated).lower(),prefs.read_text())
    prefs.write_text(t)
    return sp.Popen([p / 'Editor/jack.exe', src], cwd=p / 'Editor')


def maximize_jack(h):
    global last_input
    check_idle()
    k = views(h)[0]
    orig = g.GetCursorPos()
    if wp.GetWindowThreadProcessId(g.GetForegroundWindow())[1] != app.pid:
        raise RuntimeError('focus')
    try:
        api.SetCursorPos(g.ClientToScreen(k, (400, 176)))
        api.SetCursorPos(g.ClientToScreen(k, (403, 178)))
        time.sleep(0.35)
        x, y = g.ClientToScreen(k, (403, 178))
        for sign in (1, -1):
            g.PostMessage(k, c.WM_MOUSEWHEEL, (4 * sign & 65535) << 16, y << 16 | x)
            time.sleep(0.18)
        if wp.GetWindowThreadProcessId(g.GetForegroundWindow())[1] != app.pid:
            raise RuntimeError('lost focus')
        check_idle()
        api.keybd_event(c.VK_SHIFT, 0, 0, 0)
        last_input = api.GetLastInputInfo()
        try:
            time.sleep(0.06)
            check_idle()
            if wp.GetWindowThreadProcessId(g.GetForegroundWindow())[1] != app.pid:
                raise RuntimeError('lost focus')
            api.keybd_event(ord('Z'), 0, 0, 0)
            last_input = api.GetLastInputInfo()
            time.sleep(0.06)
            check_idle()
        finally:
            api.keybd_event(ord('Z'), 0, c.KEYEVENTF_KEYUP, 0)
            api.keybd_event(c.VK_SHIFT, 0, c.KEYEVENTF_KEYUP, 0)
            last_input = api.GetLastInputInfo()
        time.sleep(1.2)
    finally:
        if not guarded or api.GetLastInputInfo() == last_input:
            api.SetCursorPos(orig)
    print('max', [(g.GetClientRect(j), g.ClientToScreen(j, (0, 0))) for j in views(h)])


def size_jack(h):
    for _ in range(3):
        if len(views(h)) == 1:
            break
        maximize_jack(h)
    if len(views(h)) != 1:
        raise ValueError('not maximized')
    k = views(h)[0]
    g.ShowWindow(h, c.SW_RESTORE)
    time.sleep(0.4)
    for i in range(4):
        x, y = g.ClientToScreen(k, (0, 0))
        w, t = g.GetClientRect(k)[2:]
        if (x, y, w, t) == (0, 0, 1920, 1080):
            return k
        l, u, r, b = g.GetWindowRect(h)
        g.SetWindowPos(h, 0, l - x, u - y, r - l + 1920 - w, b - u + 1080 - t, c.SWP_NOZORDER | c.SWP_NOACTIVATE | 1024)
        time.sleep(0.65)
    print('actual', g.GetWindowRect(h), g.GetClientRect(k), g.ClientToScreen(k, (0, 0)))
    raise ValueError('size')


def start_gams(log):
    env = {k: v for k, v in os.environ.items() if not k.startswith('GAMS_')}
    if args.present_trace:
        env.update(GAMS_PRESENT_TRACE="1", GAMS_LOAD_TRACE="1", QT_FORCE_STDERR_LOGGING="1")
    env.update(GAMS_BENCH_ANIM=str(int(animated)),GAMS_VIEW_TRACE="1",QT_FORCE_STDERR_LOGGING="1")
    env["GAMS_BENCH_DIRECT"] = str(args.direct)
    env.update(QT_QPA_PLATFORM='windows', QT_WIDGETS_RHI=str(args.compose),
               QT_WIDGETS_RHI_BACKEND='vulkan', GAMS_SYNTHETIC_VIEW_BENCHMARK=str(src),
               GAMS_BENCH_MODE=str(args.mode),GAMS_BENCH_RENDERER=args.api, GAMS_BENCH_NATIVE='1', GAMS_BENCH_MAP='1',
               GAMS_BENCH_STATIC='1', GAMS_BENCH_EXTERNAL_MS=str((args.warm + args.seconds + 9 + extra_seconds) * 1000),
               GAMS_BENCH_FOV=str(args.fov))
    return sp.Popen([p / args.exe, '--gtest_filter=EditorLayoutTest.FixedCameraViewportBenchmark'], env=env, stdout=log, stderr=sp.STDOUT)


def ready_gams():
    for i in range(280):
        time.sleep(0.2)
        if app.poll() is not None:
            break
        for h in windows():
            if g.GetWindowText(h) == 'GAMS camera benchmark' and b'external ready' in (out / 'launch.log').read_bytes():
                target = b'CPU wireframe 1920x1080' if args.exe=='prism_wire.exe' else b'GPU target 1920x1080'
                if target not in (out / 'launch.log').read_bytes():
                    raise RuntimeError('wrong GPU size')
                activate_qa(h)
                return h
    raise ValueError('no GAMS benchmark window')


def active(k):
    check_idle()
    if wp.GetWindowThreadProcessId(g.GetForegroundWindow())[1] != app.pid:
        raise RuntimeError('focus lost')
    if g.GetClientRect(k) != (0, 0, 1920, 1080) or g.ClientToScreen(k, (0, 0)) != (0, 0):
        raise RuntimeError('viewport changed')


class GpuCounters:
    """One interval of Windows per-process GPU engine time and dedicated allocation."""

    def __init__(self, pid):
        import win32pdh as pdh
        self.pdh = pdh
        self.query = pdh.OpenQuery()
        self.engines = self.counters(pid, "GPU Engine", "Utilization Percentage")
        self.memory = self.counters(pid, "GPU Process Memory", "Dedicated Usage")

    def counters(self, pid, category, name):
        pdh = self.pdh
        _, instances = pdh.EnumObjectItems(None, None, category, pdh.PERF_DETAIL_WIZARD)
        return [pdh.AddCounter(self.query, f"\\{category}({item})\\{name}")
                for item in set(instances) if item.startswith(f"pid_{pid}_")]

    def start(self):
        self.pdh.CollectQueryData(self.query)

    def finish(self):
        pdh = self.pdh
        try:
            pdh.CollectQueryData(self.query)
            def read(counter):
                return pdh.GetFormattedCounterValue(counter, pdh.PDH_FMT_DOUBLE)[1]
            if not self.engines or not self.memory:
                raise ValueError("GPU counters unavailable for the target process")
            return dict(busiest_engine_pct=max(map(read, self.engines)),
                        dedicated_bytes=sum(map(read, self.memory)))
        finally:
            pdh.CloseQuery(self.query)


def replay(k):
    active(k)
    api.SetCursorPos((960, 540))
    time.sleep(0.4)
    def jack_mode(mode):
        def click(x,y,menu=False):
            global last_input
            check_idle()
            api.SetCursorPos((x,y))
            time.sleep(.22)
            active(k)
            target=g.WindowFromPoint((x,y))
            if wp.GetWindowThreadProcessId(target)[1]!=app.pid or (menu and g.GetClassName(target)!='QPopup') or (not menu and target!=k):
                raise RuntimeError('unexpected view selector')
            api.mouse_event(c.MOUSEEVENTF_LEFTDOWN,0,0,0,0)
            api.mouse_event(c.MOUSEEVENTF_LEFTUP,0,0,0,0)
            last_input = api.GetLastInputInfo()
            time.sleep(.55)
            check_idle()
        click(16,10)
        click(55,{0:181,4:113,5:135,6:158}[mode],True)
        api.SetCursorPos((960,540))
        time.sleep(.9)
        active(k)
    if args.task == 'fixture':
        if not is_jack:
            raise ValueError('J.A.C.K. only')
        from PIL import Image
        for mode in (6, 4, 5, 0):
            jack_mode(mode)
            capture = out / f"proof{mode}.csv"
            if g.GetAncestor(g.WindowFromPoint((960,540)),2) != g.GetAncestor(k,2):
                raise RuntimeError('obscured')
            sp.run([p/'proof.exe','0','0','1920','1080','.68',capture],check=True)
            active(k)
            with Path(str(capture)+'.bgra').open('rb') as stream:
                data = stream.read(1920*1080*4)
            frame = Image.frombytes('RGB',(1920,1080),data,'raw','BGRX')
            if all(a == b for a,b in frame.crop((100,100,1850,1000)).getextrema()):
                raise ValueError("blank viewport")
            frame.save(out / f"mode{mode}.png")
        return
    if is_jack:
        jack_mode(args.mode)
    delta = args.jack_delta if is_jack else args.gams_delta
    if args.snapshots:
        active(k)
        if g.GetAncestor(g.WindowFromPoint((960,540)),2) != g.GetAncestor(k,2):
            raise RuntimeError('obscured')
        sp.run([p/'proof.exe','0','0','1920','1080','.68',out/'proof.csv'],check=True)
        active(k)
    hud = None
    warm = time.perf_counter()
    for i in range(80 * round(120 * args.warm / 80)):
        if guarded and i%20 == 0:
            active(k)
        if i==240 and args.hud:
            active(k)
            hud=sp.Popen([p/'hud.exe','550','360','820','360','6.5',out/'hud.csv'])
        g.PostMessage(k, c.WM_MOUSEWHEEL, ((delta if i % 80 < 40 else -delta) & 65535) << 16, 540 << 16 | 960)
        time.sleep(max(0,warm+(i+1)/120-time.perf_counter()))
    if hud and hud.wait(timeout=4):
        print("HUD unavailable")
    if args.task=='click':
        if is_jack: raise ValueError('editor pick probe only')
        active(k)
        with (out/'clicks.csv').open('w',newline='') as stream:
            wr=csv.writer(stream)
            wr.writerow(['i','x','y','dispatch_ms'])
            for i in range(args.seconds):
                active(k)
                x,y=[(960,690),(460,560),(1280,350),(1080,820)][i%4]
                start=time.perf_counter()
                g.SendMessage(k,c.WM_LBUTTONDOWN,c.MK_LBUTTON,y << 16 | x)
                g.SendMessage(k,c.WM_LBUTTONUP,0,y << 16 | x)
                wr.writerow([i,x,y,(time.perf_counter()-start)*1000])
                time.sleep(.25)
                g.PostMessage(k,c.WM_KEYDOWN,c.VK_ESCAPE,1)
                g.PostMessage(k,c.WM_KEYUP,c.VK_ESCAPE,1)
                time.sleep(max(0,start+1-time.perf_counter()))
        (out/'resources.json').write_text('{}')
        return
    if args.task=='rotate':
        if is_jack: raise ValueError('unverified J.A.C.K. rotate binding')
        g.PostMessage(k,c.WM_RBUTTONDOWN,c.MK_RBUTTON,540 << 16 | 960)
    time.sleep(0.3)
    active(k)
    counters = GpuCounters(app.pid) if args.gpu else None
    # Sample a fixed strip clear of the cursor and the top-left FPS display.
    with sp.Popen([args.meter, ('300' if args.task in ('still','stillwire') else '550'), ('515' if args.task=='stillwire' else '414' if args.task=='still' else '569' if args.mode==4 else '360'), '820', '360', str(args.seconds + 2 + extra_seconds), out / 'display.csv'], stderr=sp.PIPE) as meter:
        line = meter.stderr.readline().decode()
        print(line, flush=True)
        clock = float(line.split()[-1])
        if args.present_trace:
            (out / 'clock.txt').write_text(str(clock), encoding="ascii")
        start = time.perf_counter()
        print('clock difference', start - clock, flush=True)
        if abs(start - clock) > 0.1:
            raise ValueError('invalid clock')
        with (out / 'events.csv').open('w', newline='') as f:
            wr = csv.writer(f)
            wr.writerow(['i', 'time_ms', 'step'] + (['planned_ms'] if args.restarts else []))
            proc = psutil.Process(app.pid)
            if counters:
                counters.start()
            proc.cpu_percent()
            for i in range(120 * args.seconds):
                # Diagnostic only. Two full returns, then 80 ticks at rest.
                if args.restarts and i % 240 >= 160:
                    continue
                target = clock + 0.75 + i / 120
                if args.restarts:
                    # With a 4250 us initial lead, probe nominal leads of
                    # 4.25, 2.5, 3.5 and 5 ms. Real refresh phase can drift.
                    target += (0, 1750, 750, -750)[i // 240 % 4] / 1e6
                time.sleep(max(0, target - time.perf_counter()))
                if i % 20 == 0:
                    active(k)
                amount = delta if i % 80 < 40 else -delta
                if args.task=='rotate':
                    amount = 2*(30-abs(i%60-30))
                    g.PostMessage(k,c.WM_MOUSEMOVE,c.MK_RBUTTON,540 << 16 | (960+amount))
                elif args.task in ('still','stillwire') or (args.task=='steps' and i%60):
                    amount = 0
                else:
                    if args.task=='steps': amount = delta if i%120==0 else -delta
                    g.PostMessage(k, c.WM_MOUSEWHEEL, (amount & 65535) << 16, 540 << 16 | 960)
                wr.writerow([i, (time.perf_counter() - clock) * 1000, amount] +
                            ([(target - clock) * 1000] if args.restarts else []))
            if args.task=='rotate':
                g.PostMessage(k,c.WM_RBUTTONUP,0,540 << 16 | 960)
            memory = proc.memory_info()
            stats = dict(cpu=proc.cpu_percent() / psutil.cpu_count(), rss=memory.rss, private=memory.private)
            if counters:
                try: stats.update(counters.finish())
                except Exception as e: print(e)
            (out / 'resources.json').write_text(json.dumps(stats))
        if meter.wait(timeout=5):
            raise RuntimeError('meter failed')
    active(k)


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDPIAware()
    parser = argparse.ArgumentParser(description='Replay a matched wheel path on two isolated 1080p QA windows')
    parser.add_argument('root', type=Path)
    parser.add_argument('label')
    parser.add_argument('kind', choices=['jack', 'gams'])
    parser.add_argument('--exe', default='gams_ui_tests.exe')
    parser.add_argument('--restarts', action='store_true', help='Move for 160 ticks and rest for 80 ticks every two seconds')
    parser.add_argument('--phase-sweep', action='store_true',
                        help='Take 36 single steps staggered across a nominal 120 Hz refresh period')
    parser.add_argument('--snapshots', action='store_true', help='Save GAMS desktop validation frames before timing')
    parser.add_argument('--scene', choices='Reef Surge Shelf Drop Abyss Abyss_static Abyss_spr Abyss_mdl Abyss_empty'.split(),required=True)
    parser.add_argument('--direct', type=int, choices=[0, 1], default=0)
    parser.add_argument('--compose', type=int, choices=[0, 1], default=0)
    parser.add_argument('--seconds', type=int, default=10)
    parser.add_argument('--jack-delta', type=int, default=4)
    parser.add_argument('--gams-delta', type=int, default=10)
    parser.add_argument('--fov', type=int, default=73)
    parser.add_argument('--warm', type=int, default=2)
    parser.add_argument('--gpu', action='store_true', help='Sample Windows PDH counters in a separate run')
    parser.add_argument('--meter', type=Path, default=None)
    parser.add_argument('--present-trace', action='store_true', help='Log GAMS acquire and submit times in a separate diagnostic run')
    parser.add_argument('--mode',type=int,default=6)
    parser.add_argument('--api',default="vulkan")
    parser.add_argument('--hud',action='store_true')
    parser.add_argument('--task',choices=['move','rotate','still','steps','click','fixture','stillwire'],default='move')
    args = parser.parse_args()
    extra_seconds = 6 if args.phase_sweep else 0
    p = args.root.resolve()
    guarded = os.environ.get('ROUND11_IDLE_ONLY') == '1'
    last_input = api.GetLastInputInfo()
    if guarded and (api.GetTickCount() - last_input) % 2**32 < 30000:
        raise InterruptedError('Waiting for an idle desktop')
    if not p.is_relative_to(Path('build_qa').resolve()) or not re.fullmatch('[a-zA-Z0-9_-]+', args.label):
        raise ValueError('Use an isolated build_qa directory and a fresh output label')
    if args.seconds < 2 or args.seconds % 2 or args.warm < 0 or args.warm % 2:
        raise ValueError('Specify even seconds to finish whole cycles')
    if not args.meter:
        args.meter = p / 'display_clock.exe'
    if not args.meter.is_file():
        raise ValueError('Build the standalone display_clock.exe in the QA directory')
    out = p / args.label
    out.mkdir(exist_ok=False)
    (out/'parameters.json').write_text(json.dumps(vars(args),default=str))
    if args.phase_sweep:
        (out / 'phase-sweep').touch()
    if args.restarts:
        (out / 'restarts').touch()
    is_jack = args.kind == 'jack'
    src = p / 'turbine' / (args.scene + '.map')
    if not src.is_file() or not src.resolve().is_relative_to(p):
        raise ValueError('Expected a local QA copy of the selected map')
    if not (p / args.exe).resolve().is_relative_to(p):
        raise ValueError('QA binaries only')
    if is_jack and (not (p / 'Editor/jack.exe').resolve().is_relative_to(p)):
        raise ValueError('Use a separate J.A.C.K. copy and isolated profile')
    animated = args.scene not in ['Abyss_static','Abyss_empty','Abyss_spr']
    original = g.GetCursorPos()
    with (out / 'launch.log').open('wb') as log:
        app = start_jack() if is_jack else start_gams(log)
        try:
            k = size_jack(wait_jack()) if is_jack else ready_gams()
            time.sleep(0.6)
            replay(k)
        finally:
            if g.GetCursorPos() == (960, 540) and (not guarded or api.GetLastInputInfo() == last_input):
                api.SetCursorPos(original)
            if is_jack:
                close_app()
            else:
                try:
                    app.wait(timeout=25 if (out/"resources.json").exists() else 1)
                except sp.TimeoutExpired:
                    close_app()
                if app.returncode:
                    raise RuntimeError('GAMS failed')
    check_idle()
    (out / 'complete').write_text('Verified foreground and 1920x1080 client at (0,0)')

"""Separate 120 Hz wheel diagnostics. Set the first scheduled lead using the warm-up DWM clock."""
import argparse
import csv
import json
import re
import subprocess as sp
import time

import psutil
from pick import root, r, wait_idle, idle, api, c, gui
from measure import here, save, load, percentile
import motion
from slow import profile, diagnose


def capture(case,folder):
    version=case[1]
    args=argparse.Namespace(scene='Abyss',api='vulkan',mode=6,task='move',warm=10,seconds=30,
        direct=1,compose=0,fov=73,exe=motion.program(version),present_trace=True,kind='gams')
    r.args=args
    r.p=root
    r.src=root/'turbine/Abyss.map'
    r.out=folder
    r.guarded=True
    r.last_input=api.GetLastInputInfo()
    r.animated=True
    r.extra_seconds=0
    if not idle():
        raise InterruptedError('desktop busy')
    folder.mkdir()
    (folder/'parameters.json').write_text(json.dumps(vars(args)))
    with (folder/'launch.log').open('wb') as log:
        r.app=r.start_gams(log)
        try:
            k=r.ready_gams()
            r.active(k)
            start=time.perf_counter()
            def step(i):
                delta=10 if i%80<40 else -10
                gui.PostMessage(k,c.WM_MOUSEWHEEL,(delta&65535)<<16,540<<16|960)
                return delta
            for i in range(1200):
                if i%10==0:
                    r.active(k)
                step(i)
                time.sleep(max(0,start+(i+1)/120-time.perf_counter()))
            time.sleep(.25)
            r.active(k)
            process=psutil.Process(r.app.pid)
            counters=r.GpuCounters(r.app.pid)
            timing=re.findall(r'pace .*?period=([\d.]+) remaining=([\d.]+).*?qpc=([\d.]+)',
                (folder/'launch.log').read_text(errors='replace'))
            period,remaining,qpc=map(float,timing[-1])
            if abs(period-1000/120)>.05:
                raise ValueError('unexpected DWM timing')
            meter=sp.Popen([root/'display_clock.exe','550','360','820','360','32',folder/'display.csv'],
                           stderr=sp.PIPE)
            try:
                origin=float(meter.stderr.readline().split()[-1])
                if abs(origin-time.perf_counter())>.05:
                    raise ValueError('clock mismatch')
                (folder/'clock.txt').write_text(str(origin))
                # Move the entire path by at most half a refresh. Do not change
                # the monitor or the replay cadence, or filter on observed lead.
                target=4.25
                lead=((qpc-origin)*1000+remaining-750)%period
                shift=(lead-target+period/2)%period-period/2
                (folder/'offset_ms.txt').write_text(str(shift))
                counters.start()
                process.cpu_percent()
                with (folder/'events.csv').open('w',newline='') as stream:
                    writer=csv.writer(stream)
                    writer.writerow(['i','time_ms','step','planned_ms'])
                    for i in range(3600):
                        planned=750+shift+i*1000/120
                        time.sleep(max(0,origin+planned/1000-time.perf_counter()))
                        if i%10==0:
                            r.active(k)
                        amount=step(i)
                        writer.writerow([i,(time.perf_counter()-origin)*1000,amount,planned])
                resources=dict(cpu=process.cpu_percent()/psutil.cpu_count(),private=process.memory_info().private)
                resources.update(counters.finish())
                (folder/'resources.json').write_text(json.dumps(resources))
                if meter.wait(timeout=5):
                    raise RuntimeError('capture failed')
                r.active(k)
            finally:
                if meter.poll() is None:
                    meter.terminate()
                    meter.wait()
            if r.app.wait(timeout=15):
                raise RuntimeError('backend test failed')
        finally:
            if r.app.poll() is None:
                r.close_app()
    r.check_idle()
    (folder/'complete').write_text('verified foreground and native size')


def run(case):
    if motion.find(case):
        return
    failures=0
    for i in range(100):
        folder=root/(motion.tag(case)+f'_try{i}')
        if folder.exists():
            continue
        wait_idle()
        print(folder.name,flush=True)
        try:
            capture(case,folder)
        except InterruptedError:
            continue
        error=motion.validate(folder,case)
        if not error:
            return
        print('excluded',error,flush=True)
        failures+=1
        if failures>=3:
            break
    raise RuntimeError(case)


if __name__=='__main__':
    rows=[]
    slow=[]
    for i in range(10,13):
        for version in (('unpaced','paced') if i!=11 else ('paced','unpaced')):
            case=('Abyss',version,30,i,'trace')
            run(case)
            folder=motion.find(case)
            motion.trace(folder)
            profile(folder)
            data=load(folder/'pacing.csv')
            entry,gaps=motion.analyze.record(folder)
            entry.update(motion.extra(gaps))
            tight=[float(p['from_event_ms']) for p in data if int(p['ticks'])==0 and 3.1<=float(p['vblank_lead_ms'])<3.6]
            entry.update(first_lead_ms=data[0]['vblank_lead_ms'],offset_ms=float((folder/'offset_ms.txt').read_text()),
                near_events=len(tight),near_submit_p95=percentile(tight,.95))
            origin=float((folder/'clock.txt').read_text())
            matches=re.findall(r'pace .*?qpc=([\d.]+) flush=1',(folder/'launch.log').read_text(errors='replace'))
            entry['flushes']=sum(750<=(float(t)-origin)*1000<30750 for t in matches)
            rows.append(entry)
            slow.extend(diagnose(entry))
            save(here/'deadline.csv',rows)
    if slow:
        save(here/'deadline_slow.csv',slow)

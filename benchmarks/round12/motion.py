"""Matched Vulkan-only 120 Hz desktop trials. A label is never overwritten."""
import argparse
import csv
import json
import os
from pathlib import Path
import re
import statistics
import subprocess
import sys
from bisect import bisect_right

from pick import idle, root, wait_idle
from measure import here, save
import analyze
from compare_display import desktop_changes


def cases():
    for scene in ('Abyss','Reef','Shelf','Drop','Abyss_static','Abyss_empty','Abyss_mdl','Abyss_spr'):
        for i in range(3):
            for version in (['base','final'] if i!=1 else ['final','base']):
                yield scene,version,30,i,'move'
    for version in ['base','final']:
        yield 'Abyss',version,60,0,'move'
        yield 'Abyss',version,30,0,'trace'
        yield 'Abyss',version,30,0,'rotate'


def tag(case):
    return 'vk6_'+'_'.join(map(str,case))


def validate(folder,case):
    if not (folder/'complete').exists():
        return 'incomplete'
    scene,version,seconds,i,task = case
    config = json.loads((folder/'parameters.json').read_text())
    if any(config.get(k)!=v for k,v in dict(scene=scene, api='vulkan', mode=6, fov=73,
            task='rotate' if task=='rotate' else 'move', direct=1, warm=10, seconds=seconds,
            present_trace=task=='trace', exe=program(version)).items()):
        return 'parameters'
    log = (folder/'launch.log').read_text(errors='replace')
    if ('[  PASSED  ] 1 test.' not in log or 'Vulkan presentation 1 read 0' not in log
            or not re.search(r'external paints \d+ checked [1-9]\d* fallback 0\b',log)
            or not any('Vulkan' in s and '1920, 1080' in s and ' style 1 ' in s and ' read 0 ' in s
                       for s in log.splitlines())):
        return 'renderer'
    with (folder/'display.csv').open() as stream:
        frames = list(csv.DictReader(stream))
    with (folder/'events.csv').open() as stream:
        events = list(csv.DictReader(stream))
    if not frames or len(events)!=120*seconds or (folder/'display.csv.bgra').stat().st_size!=9600*len(frames):
        return 'truncated'
    stop = 750+seconds*1000
    if float(frames[0]['present_ms'])>750 or float(frames[-1]['present_ms'])<stop:
        return 'capture window'
    if any(int(f['accumulated'])>1 for f in frames if 750<=float(f['present_ms'])<stop):
        return 'merged frames'
    for j,event in enumerate(events):
        if int(event['i'])!=j or abs(float(event['time_ms'])-750-j*1000/120)>1000/120:
            return 'input timing'
        expected=2*(30-abs(j%60-30)) if task=='rotate' else (10 if j%80<40 else -10)
        if int(event['step'])!=expected:
            return 'wheel path'
    return ''


def program(version):
    if version=='unpaced':
        return 'verify/diagnostic.exe'
    if version in ('diagnostic','paced'):
        return 'verify/gams_ui_tests.exe'
    return 'clean/'+('before.exe' if version=='base' else 'gams_ui_tests.exe')


def find(case):
    for path in sorted(root.glob(tag(case)+'_try*')):
        if not validate(path,case):
            return path


def run(case):
    if find(case):
        return
    scene,version,seconds,i,task = case
    failures=0
    while failures<3:
        wait_idle()
        label = tag(case)
        n = 0
        while (root/f'{label}_try{n}').exists():
            n += 1
        label += f'_try{n}'
        args = [sys.executable,'-B','benchmarks/round11/replay.py',root,label,'gams',
                '--scene',scene,'--api','vulkan','--direct','1','--seconds',str(seconds),
                '--mode','6','--warm','10','--gpu','--snapshots','--exe',program(version)]
        if task=='trace':
            args += ['--present-trace']
        elif task=='rotate':
            args += ['--task','rotate']
        elif scene=='Abyss' and i==0:
            args += ['--hud']
        print(label,flush=True)
        process=subprocess.run(args,env=dict(os.environ,ROUND11_IDLE_ONLY='1'))
        if process.returncode and not idle():
            print('interrupted',label,flush=True)
            continue
        reason = 'process' if process.returncode else validate(root/label,case)
        if not reason:
            return
        failures+=1
        print('excluded',label,reason,flush=True)
    raise RuntimeError(f'needs diagnosis: {case}')


def extra(gaps):
    return {'over8_33':sum(g>8.33 for g in gaps),'over12_5':sum(g>12.5 for g in gaps)}


def trace(folder):
    origin = float((folder/'clock.txt').read_text())
    presents = []
    pattern=r'present acquire_ns=(\d+) record_us=([\d.]+) submit_us=([\d.]+) qpc=([\d.]+)'
    slots={}
    wheels=[]
    for line in (folder/'launch.log').read_text(errors='replace').splitlines():
        matched=re.search(pattern,line)
        if matched:
            a,b,c,t=matched.groups()
            presents.append(dict(latest_submit_ms=round((float(t)-origin)*1000,5),
                acquire_ms=int(a)/1e6,record_ms=float(b)/1000,submit_ms=float(c)/1000,
                gpu_ms='N/A',paint_ms='N/A'))
        elif line.startswith('r12wheel '):
            wheels.append((float(line.split()[1])-origin)*1000)
        elif presents and line.startswith('r12gpu '):
            fields=dict(item.split('=') for item in line.split()[1:])
            slot=int(fields.pop('slot'))
            previous=float(fields.pop('previous_ms'))
            # The Vulkan query result belongs to the previous use of this slot.
            if slot>=0:
                if previous>=0 and slot in slots:
                    slots[slot]['gpu_ms']=previous
                slots[slot]=presents[-1]
            presents[-1].update({k:int(v) for k,v in fields.items()})
        elif presents and line.startswith('r12cpu '):
            presents[-1].update({k:int(v) for k,v in (item.split('=') for item in line.split()[1:])})
        elif presents and line.startswith('r12frame '):
            presents[-1]['paint_ms']=float(line.split()[9])
    if not presents:
        raise ValueError('missing submit times')
    steady=[p for p in presents if 750<=p['latest_submit_ms']<30750]
    if not steady or any(set(p)!=set(steady[0]) for p in steady):
        raise ValueError('inconsistent submit trace')
    save(folder/'submits.csv',steady)
    changes = [t for t in desktop_changes(folder,30750)[0] if 750<=t<30750]
    rows=[]
    j=0
    for previous,current in zip(changes,changes[1:]):
        while j+1<len(presents) and presents[j+1]['latest_submit_ms']<=current:
            j+=1
        fields=presents[j]
        t=fields['latest_submit_ms']
        count=bisect_right(wheels,current)-bisect_right(wheels,previous) if wheels else 'N/A'
        rows.append(dict(previous_ms=previous,desktop_ms=current,gap_ms=round(current-previous,6),
            wheel_events=count,since_submit_ms=round(current-t,5),**fields))
    save(folder/'aligned.csv',rows)


def report():
    rows=[]
    groups={}
    for case in cases():
        f=find(case)
        if f is None:
            print('missing',tag(case))
            continue
        row,gaps=analyze.record(f)
        row.update(extra(gaps))
        rows.append(row)
        if case[-1]=='trace':
            trace(f)
        if case[2]==30 and case[-1]=='move':
            groups.setdefault(case[:2],[]).append((row,gaps))
    pooled=[]
    for (scene,version),items in groups.items():
        if len(items)!=3:
            continue
        gaps=[t for _,intervals in items for t in intervals]
        entry=dict(scene=scene,version=version,runs=3,
            **analyze.summarize(gaps,sum(r['changes'] for r,_ in items),90),**extra(gaps))
        entry['raw_changes_s']=round(sum(r['raw_hash_changes'] for r,_ in items)/90,3)
        for k in ('cpu','gpu','privateMiB','vramMiB'):
            values=[r[k] for r,_ in items if r[k]!='N/A']
            entry[k]=round(statistics.mean(values),3) if len(values)==3 else 'N/A'
        pooled.append(entry)
    save(here/'motion.csv',rows)
    if pooled:
        save(here/'comparison.csv',pooled)
    print(len(rows),'runs',len(pooled),'groups')


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('action',choices=['run','report'])
    parser.add_argument('--version',choices=['base','final'])
    parser.add_argument('--scene')
    args=parser.parse_args()
    if args.action=='report':
        report()
    else:
        for case in cases():
            if args.version and case[1]!=args.version:
                continue
            if args.scene and case[0]!=args.scene:
                continue
            run(case)

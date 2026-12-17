"""Recompute DXGI results. Intervals never cross a process boundary."""
import csv
import json
import math
import re
import statistics as st
import sys
from pathlib import Path
from PIL import Image

sys.path.insert(0,'tools/performance')
from compare_display import desktop_changes

root = Path('build_qa/round11')
out = Path(__file__).parent
legacy = dict(oldgamstex4='bf6',oldgamstex6='bf6',oldgamswire4='bf4',oldgamswire6='bf4',wire162207='bf4')
def summarize(gaps, changes, seconds):
    ordered = sorted(gaps)
    def quant(q):
        return round(ordered[math.ceil(len(gaps)*q)-1],3) if gaps else 'N/A'
    def low(q):
        return round(1000/st.mean(ordered[-math.ceil(len(gaps)*q):]),2) if gaps else 'N/A'
    return dict(seconds=seconds, changes=changes, updates_s=round(changes/seconds,3), intervals=len(gaps),
        low1=low(.01),low01=low(.001),p50=quant(.5),p95=quant(.95),p99=quant(.99),max_ms=quant(1),
        over16_67=sum(t>16.67 for t in gaps), over33_33=sum(t>33.33 for t in gaps),over50=sum(t>50 for t in gaps))

def extract(d):
    for key, size in [('proof',(1920,1080)),('hud',(510,48))]:
        raw = d/(key+'.csv.bgra')
        if not raw.exists(): continue
        with raw.open('rb') as f:
            for i in range(1,6):
                data = f.read(size[0]*size[1]*4)
                if not data: break
                name = d/('camera.png' if key=='proof' else f'hud{i}.png')
                if not name.exists():
                    Image.frombytes('RGB',size,data,'raw','BGRX').save(name)
                if key=='proof': break

def record(d):
    if d.name in legacy:
        group,scene,task = legacy[d.name],'Abyss','move'
    elif (d/'parameters.json').exists():
        opts = json.loads((d/'parameters.json').read_text())
        if not re.fullmatch(r'(vk|gl|ja|bf)[0456]', d.name[:3]): return
        group,scene,task = d.name[:3],opts['scene'],opts['task']
    else: return
    if task in ('click','fixture'): return
    with (d/'events.csv').open() as f:
        events = list(csv.DictReader(f))
    duration = len(events)//120
    stop = 750 + duration*1000
    stamps,_,miss = desktop_changes(d,stop)
    stamps = [t for t in stamps if 750<=t<stop]
    gaps = [b-a for a,b in zip(stamps,stamps[1:])]
    with (d/'display.csv').open() as f:
        hashes=[r['pixel_hash'] for r in csv.DictReader(f) if 750<=float(r['present_ms'])<stop]
    raw=sum(a!=b for a,b in zip(hashes,hashes[1:]))
    res = json.loads((d/'resources.json').read_text())
    late = max(float(e['time_ms'])-750-int(e['i'])*1000/120 for e in events)
    log = (d/'launch.log').read_text(errors='replace')
    stats = [s for s in log.splitlines() if 'draws ' in s and '1920, 1080' in s]
    last = stats[-1] if stats and group!='bf4' else ''
    def field(pattern,source=last):
        m=re.search(pattern,source)
        return m.group(1) if m else 'N/A'
    latency=[]
    if task=='steps':
        for e in events:
            if not int(e['step']): continue
            start=float(e['time_ms'])
            found=next((x-start for x in stamps if 0<x-start<500),None)
            if found is not None: latency.append(found)
    def mem(k):
        return round(res[k]/2**20,2) if k in res else 'N/A'
    data=dict(tag=d.name,group=group,scene=scene,task=task,**summarize(gaps,len(stamps),duration),
              raw_hash_changes=raw,unique_hashes=len(set(hashes)),missed=miss,late_ms=round(late,3),cpu=round(res['cpu'],2),
              gpu=round(res['busiest_engine_pct'],2) if 'busiest_engine_pct' in res else 'N/A',
              privateMiB=mem('private'),vramMiB=mem('dedicated_bytes'),
              open_ms=field(r'open_ms=([\d.]+)',log),paint_ms=field(r'first_paint_ms=([\d.]+)',log),
              draws=field(r'draws (\d+)'),triangles=field(r'triangles (\d+)'),lines=field(r'lines (\d+)'),
              brushBytes=field(r'uploads (\d+)'),actorBytes=field(r'uploads \d+ (\d+)'),
              textureBytes=field(r'uploads \d+ \d+ (\d+)') if group[:2]!='gl' else 'N/A',
              readBytes=field(r'read (\d+)'),directFallback=field(r'fallback (\d+)',log) if group[:2]=='vk' else 'N/A',
              steps=len(latency),inputP50=round(st.median(latency),3) if latency else 'N/A',
              inputP95=round(sorted(latency)[math.ceil(len(latency)*.95)-1],3) if latency else 'N/A')
    extract(d)
    return data,gaps

def save(name,rows):
    if not rows: return
    with (out/name).open('w',newline='',encoding='utf-8') as f:
        w=csv.DictWriter(f,fieldnames=rows[0].keys())
        w.writeheader()
        w.writerows(rows)

if __name__=='__main__':
    clicks=[]
    for f in sorted(root.glob('*/clicks.csv')):
        if not (f.parent/'complete').exists(): continue
        with f.open() as stream:
            times=sorted(float(r['dispatch_ms']) for r in csv.DictReader(stream))
        clicks.append(dict(tag=f.parent.name,n=len(times),p50=round(st.median(times),3),
                           p95=round(times[math.ceil(.95*len(times))-1],3),max=round(max(times),3)))
    save('clicks.csv',clicks)
    rows=[]
    groups={}
    for file in sorted(root.glob('*/complete')):
        # Secondary repeats have their own validation, retry selection and tables.
        if re.match(r'^(vk|gl|ja)[0456][012]_', file.parent.name):
            continue
        if 'control_' in file.parent.name and '_retry' in file.parent.name:
            continue
        result=record(file.parent)
        if not result: continue
        r,intervals=result
        rows.append(r)
        if r['scene']=='Abyss' and r['task']=='move' and r['seconds']==30:
            groups.setdefault(r['group'],[]).append((r,intervals))
    save('measurements.csv',rows)
    pooled=[]
    for name,items in groups.items():
        infos=[r for r,_ in items]
        samples=[t for _,gaps in items for t in gaps]
        row=dict(group=name,runs=len(items),**summarize(samples,sum(r['changes'] for r in infos),len(items)*30))
        row['raw_changes_s']=round(sum(r['raw_hash_changes'] for r in infos)/(len(items)*30),3)
        for k in ('cpu','gpu','privateMiB','vramMiB'):
            vals=[r[k] for r in infos if r[k]!='N/A']
            row[k]=round(st.mean(vals),2) if vals else 'N/A'
        pooled.append(row)
        print(name,row['runs'],row['updates_s'],row['low1'],row['p95'])
    save('comparison.csv',pooled)

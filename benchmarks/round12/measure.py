"""Pair an expected world brush, the editor's selection and its visible red tint."""
import csv
import json
import math
from pathlib import Path
import sys

root = Path('build_qa/round12')
here = Path(__file__).parent


def load(path):
    with path.open() as stream:
        return list(csv.DictReader(stream))


def save(path, rows):
    if not rows:
        raise ValueError(f'no samples for {path}')
    with path.open('w', newline='') as output:
        writer = csv.DictWriter(output, rows[0].keys())
        writer.writeheader()
        writer.writerows(rows)


def percentile(data, q):
    return round(sorted(data)[math.ceil(q * len(data))-1], 4) if data else 'N/A'


def state(strip):
    # Each 40x4 region lies inside one SLATE face. Require the other face
    # to return to slate at the same time. Ignore every other pixel.
    if len(strip) != 9600:
        raise ValueError('truncated capture')
    value = []
    for col in (78,522):
        red = normal = 0
        for row in range(4):
            offset = (600*row+col-20)*4
            for j in range(offset,offset+160,4):
                b,g,r = strip[j:j+3]
                red += r > 150 and g < 65 and b < 75
                normal += b > g > r and b >= 70 and r < 120
        value.append(1 if red>=144 else 0 if normal>=144 else -1)
    return {(1,0):0,(0,1):1,(0,0):-1}.get(tuple(value), -2)


def measure(folder):
    if not (folder/'complete').exists():
        raise ValueError(f'incomplete {folder}')
    config = json.loads((folder/'parameters.json').read_text())
    origin = float((folder/'clock.txt').read_text())
    with (folder/'events.csv').open() as stream:
        events = list(csv.DictReader(stream))
    lines = (folder/'launch.log').read_text(errors='ignore').splitlines()
    picks = [line.split()[1:] for line in lines if line.startswith('r12pick ')]
    paints = [line.split()[1:] for line in lines if line.startswith('r12frame ')]
    if not len(events)==len(picks)==config['count']:
        raise ValueError(f'input mismatch {folder}: {len(events)} events, {len(picks)} picks')
    if not any('Vulkan' in line and '1920, 1080' in line for line in lines):
        raise ValueError('no Vulkan sample')
    display = []
    with (folder/'display.csv.bgra').open('rb') as pixels, (folder/'display.csv').open() as stream:
        for frame in csv.DictReader(stream):
            t = origin + float(frame['present_ms'])/1000
            display.append((t,state(pixels.read(9600)),int(frame['accumulated'])))
        if pixels.read(1):
            raise ValueError('extra pixels')
    if not display or display[0][0] > float(events[0]['start']) or display[-1][0] < float(events[-1]['start']):
        raise ValueError('missing coverage')
    result = []
    for i,(event,pick) in enumerate(zip(events,picks)):
        start = float(event['start'])
        end = float(events[i+1]['start']) if i+1<len(events) else start+1
        actual = tuple(map(int,pick[2:6]))
        expected = int(event['expected'])
        if (expected!=i%2 or int(event['i'])!=i or int(event['x'])!=(738,1182)[expected]
                or int(event['y'])!=501 or abs(start-origin-.75-i)>1/120
                or list(map(float,pick[9:12])) != [-16.,0.,64.] or pick[12]!='0'):
            raise ValueError(f'input, pose or revision mismatch {folder} {i}')
        enter = float(pick[0])
        previous = next((s for t,s,_ in reversed(display) if t<start),-2)
        samples = [(j,t,s,n) for j,(t,s,n) in enumerate(display) if start<=t<end]
        paint = next((f for f in paints if int(f[1])>int(pick[1]) and enter<=float(f[0])<end
                      and tuple(map(int,f[2:4]))==(0,expected)),None)
        status = 'paired'
        shown = next((s for s in samples if s[2]==expected),None)
        if actual[0] < 0:
            status='miss'
        elif actual!=(0,expected,0,expected):
            status='wrong'
        elif not start<=enter<end or previous!=(-1 if not i else 1-expected):
            status='unpaired'
        elif not shown:
            status='timeout'
        elif shown[1]<enter or shown[3]>1 or not paint:
            status='unpaired'
        result.append(dict(label=folder.name,i=i,expected=expected,hit_entity=actual[0],hit_brush=actual[1],
            selected_entity=actual[2],selected_brush=actual[3],status=status,source_frame=pick[1],
            display_frame=shown[0] if shown else 'N/A',queue_ms=round(1000*(enter-start),4),
            dispatch_ms=round(1000*(float(event['returned'])-start),4),ray_ms=float(pick[6]),
            point_ms=float(pick[7]),handler_ms=float(pick[8]),
            highlight_ms=round(1000*(shown[1]-start),4) if status=='paired' else 'N/A',
            **{key:float(paint[j]) if paint else 'N/A' for j,key in enumerate(
                ['direct','read_bytes','static_bytes','tex_bytes','paint_ms','record_ms','finish_ms',
                 'gpu_ms','visibility_ms','rebuilds','pipelines','actor_bytes'],4)}))
    save(folder/'paired.csv',result)
    return result


def accepted(label, count, engine, mode):
    for folder in [root/label, *sorted(root.glob(label+'_try*'))]:
        if not (folder/'complete').exists():
            continue
        config=json.loads((folder/'parameters.json').read_text())
        if config != dict(count=count,engine=engine,direct=mode):
            raise ValueError(f'prefix reused for different parameters: {label}')
        try:
            return measure(folder)
        except ValueError as error:
            print('excluded',folder,error,flush=True)


def summary(label, rows):
    out=dict(group=label,n=len(rows))
    for s in ['paired','miss','wrong','timeout','unpaired']:
        out[s]=sum(r['status']==s for r in rows)
    for key in list(rows[0])[10:]:
        data=[r[key] for r in rows if r[key]!='N/A']
        for p in [50,95,99]:
            out[f'{key}_p{p}']=percentile(data,p/100)
    return out


if __name__=='__main__':
    rows=[]
    for prefix in sys.argv[1:]:
        for mode in ['default','1','0']:
            batch=[]
            for i in range(3):
                label=f'{prefix}_{mode}_{i}'
                data=accepted(label,100,'before.exe' if prefix=='base' else 'gams_ui_tests.exe',mode)
                if not data:
                    continue
                batch.extend(data)
                rows.append(summary(data[0]['label'],data))
                print(data[0]['label'],rows[-1]['paired'],rows[-1]['highlight_ms_p95'])
            if len(batch)==300:
                rows.append(summary(f'{prefix}_{mode}',batch))
    save(here/'clicks.csv',rows)

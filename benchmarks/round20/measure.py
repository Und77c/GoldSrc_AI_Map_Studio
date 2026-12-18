"""Check both selected IDs and visible wire colors, then pool runs by build."""
import csv
import math
from pathlib import Path
from statistics import median
import sys

qa = Path('build_qa/round20')


def state(strip):
    if len(strip)!=9600:
        raise ValueError('short DXGI strip')
    states = []
    for center in (98,502):
        pixels = b''.join(strip[4*(600*y+center-69):4*(600*y+center+70)] for y in range(4))
        rgb = [pixels[i:i+3] for i in range(0,len(pixels),4)]
        red = rgb.count(bytes.fromhex('4545ff'))
        grey = rgb.count(bytes.fromhex('d4c5a4'))
        states.append(1 if red>=140 and grey==0 else 0 if grey>=140 and red==0 else -1)
    return {(1,0):1, (0,1):2, (0,0):0}.get(tuple(states),-1)


def read(folder):
    log = (folder/'launch.log').read_text(encoding='utf8',errors='replace')
    for token in ['points=256 omitted=0','mode=4 ','Vulkan','GPU target 1920x1080',
                  'Vulkan presentation 0 read 8294400','[  PASSED  ] 1 test.']:
        if token not in log:
            raise ValueError(f'{folder} missing {token}')
    picks = [l.split() for l in log.splitlines() if l.startswith('r12pick ')]
    frames = [l.split() for l in log.splitlines() if l.startswith('r12frame ')]
    with (folder/'events.csv').open() as stream:
        events = list(csv.DictReader(stream))
    if len(picks)!=len(events) or not picks:
        raise ValueError('input mismatch')
    origin = float((folder/'clock.txt').read_text())
    display = []
    with (folder/'display.csv.bgra').open('rb') as pixels, (folder/'display.csv').open() as stream:
        for row in csv.DictReader(stream):
            display.append((origin+float(row['present_ms'])/1000, state(pixels.read(9600)),
                            int(row['accumulated']), row['pixel_hash']))
        if pixels.read(1):
            raise ValueError('extra DXGI strip')
    results = []
    for i,(event,pick) in enumerate(zip(events,picks)):
        start = float(event['start'])
        end = float(events[i+1]['start']) if i+1<len(events) else start+.3
        expected = 1+i%2
        enter = float(pick[1])
        prior = next((s for t,s,_,_ in reversed(display) if t<start),-1)
        shown = next((f for f in display if start<=f[0]<end and f[1]==expected),None)
        paint = next((f for f in frames if int(f[2])>int(pick[2]) and enter<=float(f[1])<end
                      and (int(f[3]),int(f[4]))==(expected,-1)),None)
        if (int(event['i'])!=i or int(event['x'])!=(758,1162)[i%2] or
            abs(start-origin-.75-i*.137)>1/120 or
            tuple(map(int,pick[3:7]))!=(expected,-1,expected,-1) or
            list(map(float,pick[10:13]))!=[-16,0,64] or pick[13]!='0' or
            prior!=(3-expected if i else 0) or not paint or paint[5:7]!=['0','8294400'] or not shown or
            not start<=enter<=shown[0] or shown[2]!=1):
            raise ValueError(f'{folder} pick {i} invalid: {pick}, prior={prior}, shown={shown}, paint={paint}')
        results.append(dict(run=folder.name,index=i,entity=expected,pick_ms=float(pick[9]),
                            dispatch_ms=round(1000*(float(event['returned'])-start),4),
                            paint_ms=round(1000*(float(paint[1])-start),4),
                            highlight_ms=round(1000*(shown[0]-start),4),strip=shown[3]))
    first = float((folder/'nav.txt').read_text())
    stamps = [float(f[1]) for f in frames if first<=float(f[1])<first+1.8]
    if len(stamps)<100:
        raise ValueError('navigation missing')
    return results,[round(1000*(b-a),4) for a,b in zip(stamps,stamps[1:])]


def save(path, rows):
    with path.open('x',newline='') as stream:
        writer = csv.DictWriter(stream,rows[0].keys())
        writer.writeheader()
        writer.writerows(rows)


if __name__ == '__main__':
    output = Path(sys.argv[1])
    summary, clicks, frames = [],[],[]
    for group in sys.argv[2:]:
        tag,*runs = group.split(',')
        samples = []
        deltas = []
        for run in runs:
            rows, intervals = read(qa/run)
            samples.extend(rows)
            deltas.extend(intervals)
            frames.extend(dict(run=run,index=i,interval_ms=v) for i,v in enumerate(intervals))
        clicks.extend(samples)
        metrics = {key:[r[key] for r in samples] for key in ('pick_ms','dispatch_ms','paint_ms','highlight_ms')}
        metrics['navigation_ms'] = deltas
        for key,data in metrics.items():
            row = dict(version=tag,metric=key,n=len(data),median=round(median(data),4),
                       p95=sorted(data)[math.ceil(.95*len(data))-1],maximum=max(data))
            print(row)
            summary.append(row)
    for side in (1,2):
        if len({r['strip'] for r in clicks if r['entity']==side})!=1:
            raise ValueError('selected pixels differ')
    save(output/'clicks.csv',clicks)
    save(output/'frames.csv',frames)
    save(output/'summary.csv',summary)

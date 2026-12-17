"""Check the workload, hits, images and presentation cadence for round 15."""
from pathlib import Path
import csv
import sys

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root/'benchmarks/round14'))
from summarize import rank, read, summarize

qa = root/'build_qa/round15'


def images(path):
    return [r.split(',')[2] for r in path.read_text(errors='replace').splitlines() if r.startswith('image,')]


def pair(before, after, out):
    lines = [read(qa/(name+'.log')) for name in (before, after)]
    assert len(lines[0]) == len(lines[1]) == 384
    hashes = [images(qa/(name+'.log')) for name in (before, after)]
    assert hashes[0] == hashes[1] and len(hashes[0]) == 12
    assert sum(r['pick'] >= 0 for r in lines[0]) == 32
    with out.open('x', newline='') as stream:
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow(['frame','visible_mdl','triangles','before_ns','after_ns','before_pick_ns',
                         'after_pick_ns','hit','sha256_equal'])
        for a,b in zip(*lines, strict=True):
            for key in ('n','visible','triangles','hit','readback','uploads'):
                assert a[key] == b[key], (key, a, b)
            n = int(a['n'])
            writer.writerow([n, int(a['visible']), int(a['triangles']), int(a['render']), int(b['render']),
                             int(a['pick']), int(b['pick']), int(a['hit']),hashes[0][n//32] if n%32 == 0 else ''])


def cadence(times):
    spans = [b-a for a,b in zip(times, times[1:])]
    assert spans and min(spans)>0
    return [len(spans), round(len(spans)*1e3/(times[-1]-times[0]),4),
            *(rank(spans,p) for p in (50,95,99,100)),
            *(sum(d>t for d in spans) for t in (1e3/60, 20, 1e3/30, 50))]


def summary(out):
    with out.open('x', newline='') as stream:
        writer = None
        for name in ('base','spr','pose','slots','clock','clip','screen','soak','readback','verified','verified-read'):
            data = read(qa/(name+'.log'))
            memory = []
            counter = qa/(name+'.memory.csv')
            if counter.exists():
                with counter.open(newline='') as file:
                    memory = list(csv.DictReader(file))
            row = summarize(name,data,memory)
            # The first pick happens after initialization. Include all probes.
            for p in (50,95,99,100):
                row[f'pick_p{p}_ms'] = rank([r['pick']/1e6 for r in data if r['pick']>=0],p)
            if writer is None:
                writer = csv.DictWriter(stream,fieldnames=row,lineterminator='\n')
                writer.writeheader()
            writer.writerow(row)


def report(out):
    with out.open('x', newline='') as stream:
        w = csv.writer(stream, lineterminator='\n')
        w.writerow(['run','raw','intervals','fps','p50','p95','p99','max','over_60hz','over20','over_30hz','over50'])
        for run,path in [('previous',root/'benchmarks/round14/desktop.csv'),('screen',qa/'screen.desktop.csv')]:
            with path.open(newline='') as file:
                rows = list(csv.DictReader(file))
            prev = None
            times = []
            for r in rows:
                if float(r['covered_fraction'])>=.9 and prev != r['pixel_hash']:
                    times.append(float(r['present_ms']))
                    prev = r['pixel_hash']
            w.writerow([run,len(rows),*cadence(times)])
        for path in sorted(qa.glob('idle-*.csv')):
            with path.open(newline='') as file:
                times = [int(r['paint_ns'])/1e6 for r in csv.DictReader(file)]
            w.writerow([path.stem,len(times),*cadence(times)])


if __name__ == '__main__':
    dst = Path(sys.argv[1])
    dst.mkdir(exist_ok=True)
    pair('base', 'clip', dst/'paired.csv')
    report(dst/'cadence.csv')
    summary(dst/'summary.csv')

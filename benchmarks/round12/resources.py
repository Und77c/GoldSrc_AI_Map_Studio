"""Summarize in-memory budget and lifetime data without joining different processes."""
import csv
import re
import statistics
from measure import root, here, save


def lines(name):
    return (root/name).read_text(errors='replace').splitlines()


def extract(name, prefix, columns):
    rows=[]
    for line in lines(name):
        if line.startswith(prefix+','):
            values=line.split(',')[1:]
            if len(values)!=len(columns):
                raise ValueError(line)
            rows.append(dict(zip(columns,values)))
    return rows


def lifetime():
    frames=[]
    for line in lines('soak.log'):
        if line.startswith('elapsed_ms='):
            frames.append({k:int(v) for k,v in re.findall(r'(\w+)=(\d+)',line)})
    if (not any('[  PASSED  ] 1 test.' in line for line in lines('soak.log'))
            or frames[-1]['elapsed_ms']<1798000 or len(frames)<50
            or any(r['scenes']!=i or r['frames']!=8*i for i,r in enumerate(frames,1))):
        raise ValueError('incomplete soak')
    save(here/'lifetime.csv',frames)
    with (root/'soak.csv').open() as stream:
        proc=list(csv.DictReader(stream))
    rows=[]
    for i in range(3):
        start=i*600
        end=start+600
        samples=[r for r in proc if max(start,5)<=float(r['elapsed'])<end]
        heaps=[r['heap'] for r in frames if max(start,5)<=r['elapsed_ms']/1000<end]
        entry=dict(start_s=start,end_s=end,process_samples=len(samples),scenes=len(heaps))
        for k in ('heap','private_bytes','working_set','handles'):
            data=heaps if k=='heap' else [int(r[k]) for r in samples]
            for op in [min,statistics.median,max]:
                entry[f'{k}_{op.__name__}']=op(data)
        rows.append(entry)
    save(here/'resources.csv',rows)
    print(frames[-1],rows[-1])


if __name__=='__main__':
    budget=extract('matrix1.log','boundary',
        ['mib','upper','brushes','resident_bytes','geometry_bytes','model_bytes','heap'])
    assert len(budget)==14
    save(here/'budget.csv',budget)
    rows=[]
    for file in ('red2cpu.log','localtests.log'):
        edits=extract(file,'local',['brushes','i','elapsed_ms','geometry_bytes','rebuilds'])
        assert len(edits)==6
        rows.extend(dict(source=file,**r) for r in edits)
    save(here/'edits.csv',rows)
    lifetime()

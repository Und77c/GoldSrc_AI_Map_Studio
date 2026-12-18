"""Validate the fixed MapMotion replay and summarize the independent large-scene check."""
import csv
import math
from statistics import median
import sys
from pathlib import Path
from measure import save

images = {}
summary = []
root = Path(sys.argv[1])
for version, labels in zip(('before','after'),sys.argv[2:4],strict=True):
    samples = []
    for label in labels.split(','):
        log = (root/f'{label}.log').read_text(encoding='utf8',errors='replace')
        if (log.count('Vulkan')<2 or log.count('1004x647')<2 or 'brushes=38802 omitted=0' not in log
                or 'eye=808,-2082,1482' not in log or '[  PASSED  ] 1 test.' not in log):
            raise ValueError(f'{label}: invalid scene or incomplete run')
        with (root/f'{label}.csv').open(encoding='utf-8-sig') as stream:
            data = list(csv.DictReader(stream))
        for phase,steps in [('image',range(0,256,16)),('f5image',range(0,256,8)),('draw',range(256)),
                            ('click',range(48)),('cold',range(128)),('warm',range(128,256))]:
            if [int(r['index']) for r in data if r['phase']==phase]!=list(steps):
                raise ValueError(f'{label}: missing {phase} samples')
        for r in data:
            if r['phase'] in ('image','f5image'):
                key = r['phase'],r['index']
                if len(r['hash'])!=64 or images.setdefault(key,r['hash'])!=r['hash']:
                    raise ValueError(f'{label}: different image at {key}')
        samples.extend(data)
    for phase in ('click','draw','wire','enter','cold','warm'):
        values = sorted(float(r['ms']) for r in samples if r['phase']==phase)
        summary.append(dict(version=version,phase=phase,n=len(values),median=round(median(values),4),
                            p95=values[math.ceil(.95*len(values))-1],maximum=values[-1],
                            over_16_67ms=sum(x>1000/60 for x in values)))
save(Path(sys.argv[4]),summary)

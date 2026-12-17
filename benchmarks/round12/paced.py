"""Abyss verification after the early partial-paint change, separate from the main matrix."""
import re
import motion
from measure import save, here
from slow import diagnose, profile


def cases():
    for i in range(3):
        yield 'Abyss','paced',30,i,'move'
        yield 'Abyss','paced',30,i,'trace'
    yield 'Abyss','paced',60,0,'move'
    yield 'Abyss','paced',30,0,'rotate'


def report():
    rows=[]
    samples=[]
    stats=[]
    slow=[]
    for case in cases():
        folder=motion.find(case)
        if folder is None:
            raise ValueError(case)
        row,gaps=motion.analyze.record(folder)
        row.update(motion.extra(gaps))
        row['flushes']='N/A'
        if case[-1]=='trace':
            motion.trace(folder)
            stats.extend(profile(folder))
            origin=float((folder/'clock.txt').read_text())
            log=(folder/'launch.log').read_text(errors='replace')
            row['flushes']=sum(750<=(float(t)-origin)*1000<30750 for t in re.findall(r'pace .*? qpc=([\d.]+) flush=1',log))
        elif case[-1]=='move' and case[2]==30:
            samples.extend(gaps)
        slow.extend(diagnose(row))
        rows.append(row)
    pooled=motion.analyze.summarize(samples,len(samples)+3,90)
    pooled.update(motion.extra(samples))
    save(here/'paced.csv',rows)
    save(here/'paced_comparison.csv',[pooled])
    save(here/'paced_profile.csv',stats)
    if slow:
        save(here/'paced_slow.csv',slow)
    print(pooled)
    print('tight events',sum(r['flushes'] for r in rows if r['flushes']!='N/A'))


if __name__=='__main__':
    for case in cases():
        motion.run(case)
    report()

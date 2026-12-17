"""Additional Abyss reproducibility checks. Do not overwrite or replace primary results."""
import argparse
from measure import save, here
import motion
from slow import diagnose, profile


def trials():
    for i in range(3,6):
        for version in (('final','base') if i%2 else ('base','final')):
            yield 'Abyss',version,30,i,'move'
    for i in range(1,4):
        yield 'Abyss','final',30,i,'trace'


def summarize():
    runs=[]
    fields=[]
    slow=[]
    all_intervals={'base':[],'final':[]}
    for case in trials():
        folder=motion.find(case)
        if not folder:
            raise ValueError(case)
        row,intervals=motion.analyze.record(folder)
        row.update(motion.extra(intervals))
        runs.append(row)
        slow.extend(diagnose(row))
        if case[-1]=='trace':
            motion.trace(folder)
            fields.extend(profile(folder))
        else:
            all_intervals[case[1]].extend(intervals)
    save(here/'repeat.csv',runs)
    save(here/'repeat_profile.csv',fields)
    if slow:
        save(here/'repeat_slow.csv',slow)
    pooled=[]
    for version,intervals in all_intervals.items():
        entry=motion.analyze.summarize(intervals,len(intervals)+3,90)
        entry.update(motion.extra(intervals))
        pooled.append(dict(version=version,**entry))
        print(version,entry)
    save(here/'repeat_comparison.csv',pooled)


if __name__=='__main__':
    args=argparse.ArgumentParser()
    args.add_argument('--report',action='store_true')
    if not args.parse_args().report:
        for test in trials():
            motion.run(test)
    summarize()

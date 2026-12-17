"""Describe long intervals using QPC observations. No inferred GPU frame ID."""
import re
from bisect import bisect_right
from measure import here, root, save, percentile, load


def diagnose(record):
    folder=root/record['tag']
    length=int(record['seconds'])
    times=[float(row['time_ms']) for row in load(folder/'events.csv')]
    display=[float(row['present_ms']) for row in load(folder/'display.csv')]
    import motion
    stamps=[t for t in motion.desktop_changes(folder,length*1000+750)[0] if 750<=t<length*1000+750]
    if len(stamps)!=int(record['changes']):
        raise ValueError('changed inputs')
    entries=[]
    for previous,current in zip(stamps,stamps[1:]):
        gap=current-previous
        if gap<=12.5:
            continue
        last=bisect_right(times,current)
        begin=bisect_right(times,previous-25)
        late=[times[i]-750-i*1000/120 for i in range(begin,last)]
        n=bisect_right(display,current)-bisect_right(display,previous)
        entries.append(dict(tag=folder.name,desktop_ms=current,gap_ms=round(gap,6),
              dxgi_frames=n,input_events=last-bisect_right(times,previous),
              recent_late_ms=round(max(late),4) if late else 'N/A',
              observation='no_intermediate_present' if n==1 else 'below_change_threshold'))
    return entries


def phases(folder):
    origin=float((folder/'clock.txt').read_text())
    pattern=r'pace interval=([\d.]+) period=([\d.]+) remaining=([\d.]+) cost=([\d.]+) ticks=(\d+) qpc=([\d.]+)'
    log=(folder/'launch.log').read_text(errors='replace')
    return [((float(t)-origin)*1000,float(interval),float(lead),int(wait),float(cost))
            for interval,period,lead,cost,wait,t in re.findall(pattern,log)]


def profile(folder):
    data=load(folder/'submits.csv')
    pacing=phases(folder)
    times=[r[0] for r in pacing]
    for row in data:
        t=float(row['latest_submit_ms'])
        index=bisect_right(times,t)-1
        if index<0:
            continue
        event,interval,lead,wait,cost=pacing[index]
        row.update(event_ms=round(event,5),input_interval_ms=interval,vblank_lead_ms=lead,ticks=wait,
                   estimated_cost_ms=cost,from_event_ms=round(t-event,4))
    if pacing and all('event_ms' in row for row in data):
        save(folder/'pacing.csv',data)
    entries=[]
    for k in data[0]:
        if k in ('latest_submit_ms','event_ms','estimated_cost_ms'):
            continue
        numbers=[float(row[k]) for row in data if row.get(k,'N/A')!='N/A']
        if numbers:
            entries.append(dict(tag=folder.name,field=k,n=len(numbers),p50=percentile(numbers,.5),
                p95=percentile(numbers,.95),p99=percentile(numbers,.99),maximum=max(numbers)))
    return entries


if __name__=='__main__':
    out=[]
    stats=[]
    for record in load(here/'motion.csv'):
        out.extend(diagnose(record))
        if '_trace_' in record['tag']:
            stats.extend(profile(root/record['tag']))
    if out:
        save(here/'slow.csv',out)
    save(here/'profile.csv',stats)
    print(len(out),'gaps above 12.5 ms,',len(stats),'profile fields')

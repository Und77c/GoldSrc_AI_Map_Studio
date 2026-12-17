"""Audit captured inputs and index only complete, individually validated trials."""
import csv
from measure import root, here, save, load
import motion


def click_index():
    directories=[]
    transitions=[]
    for group in load(here/'clicks.csv'):
        if group['n']!='100':
            continue
        name=group['group']
        folder=root/name
        assert all(group[key]=='0' for key in ('wrong','timeout','miss','unpaired')),name
        assert group['paired']=='100'
        picks=load(folder/'paired.csv')
        assert len(picks)==100
        expected_direct=name.startswith('final_1_')
        read=0 if expected_direct else 8294400 if name.startswith('final_') else 24883200
        for row in picks:
            i=int(row['i'])
            assert row['status']=='paired' and int(row['expected'])==i%2
            assert row['hit_brush']==row['selected_brush']==row['expected']
            assert row['hit_entity']==row['selected_entity']=='0'
            assert float(row['direct'])==int(expected_direct) and float(row['read_bytes'])==read
        events=load(folder/'events.csv')
        assert len(events)==len(picks)
        start=float(events[0]['start'])
        stop=float(events[-1]['start'])+1
        swaps=0
        for line in (folder/'launch.log').read_text(errors='replace').splitlines():
            if line.startswith('r12swap ') and start<=float(line.split()[1])<=stop:
                swaps+=1
        directories.append(dict(path=name,trial='pick',events=len(events),swaps=swaps,
                                backend='Vulkan',status=(folder/'complete').read_text().strip()))
    assert len(directories)==18
    for log in [*(root/f['path']/'launch.log' for f in directories),*sorted(root.glob('release_quick*.log'))]:
        lines=log.read_text(errors='replace').splitlines()
        current=None
        source=log.parent.name if log.name=='launch.log' else log.name
        for line in lines:
            fields=line.split()
            if line.startswith('r12state '):
                if current:
                    current['duration_ms']=fields[3].split('=')[1]
                current=dict(source=source,qpc=fields[1],state=fields[2],duration_ms='N/A',frames=0,
                    read_bytes=0,geometry_bytes=0,texture_bytes=0,actor_bytes=0,rebuilds=0,swaps=0)
                transitions.append(current)
            elif current and line.startswith('r12frame '):
                current['frames']+=1
                for i,key in ((6,'read_bytes'),(7,'geometry_bytes'),(8,'texture_bytes'),(14,'rebuilds'),(16,'actor_bytes')):
                    current[key]+=int(fields[i])
            elif current and line.startswith('r12swap '):
                current['swaps']+=1
    save(here/'transitions.csv',transitions)
    return directories


if __name__=='__main__':
    index=click_index()
    print(len(index),'click runs')
    tests=list(motion.cases())
    excluded=[]
    for case in tests:
        folder=motion.find(case)
        assert folder,case
        for attempt in sorted(root.glob(motion.tag(case)+'_try*')):
            if attempt.resolve()!=folder.resolve():
                excluded.append(dict(path=attempt.name,reason=motion.validate(attempt,case) or 'duplicate'))
        index.append(dict(path=folder.name,trial=case[-1],events=case[2]*120,swaps='N/A',
                          backend='Vulkan',status='verified'))
    measured=load(here/'motion.csv')
    assert len(measured)==len(tests) and {r['tag'] for r in measured}=={r['path'] for r in index[18:]}
    assert all(float(r['readBytes'])==0 and int(r['directFallback'])==0 for r in measured)
    assert len(load(here/'comparison.csv'))==len([c for c in tests if c[2]==30 and c[-1]=='move'])//3
    assert all(int(r['changed'])==0 for key in ('pixels','direct') for r in load(here/f'{key}.csv'))
    assert len(load(here/'budget.csv'))==14
    save(here/'index.csv',index)
    with (here/'excluded.csv').open('w',newline='') as stream:
        writer=csv.DictWriter(stream,fieldnames=['path','reason'])
        writer.writeheader()
        writer.writerows(excluded)
    print('verified',len(measured),'motion trials,',len(excluded),'excluded attempts')

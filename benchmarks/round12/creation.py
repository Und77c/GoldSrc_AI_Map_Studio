"""One extra Vulkan diagnostic run. Keep object creation out of timed comparisons."""
import re
import motion
from measure import here, save
from slow import profile, diagnose

if __name__=='__main__':
    case=('Abyss','diagnostic',30,0,'trace')
    motion.run(case)
    folder=motion.find(case)
    motion.trace(folder)
    row,gaps=motion.analyze.record(folder)
    row.update(motion.extra(gaps))
    save(here/'diagnostic.csv',[row])
    save(here/'diagnostic_profile.csv',profile(folder))
    origin=float((folder/'clock.txt').read_text())
    rows=[]
    pattern=r'r12resource ([\d.]+) ([\w-]+) us=([\d.]+) bytes=(-?\d+) success=(\d+)'
    for qpc,kind,duration,size,success in re.findall(pattern,(folder/'launch.log').read_text(errors='replace')):
        elapsed=round((float(qpc)-origin)*1000-750,5)
        rows.append(dict(from_measurement_ms=elapsed,resource=kind,us=duration,
                         buffer_bytes=size if size!='-1' else 'N/A',created=success))
    assert any('pipeline' in r['resource'] for r in rows)
    save(here/'creation.csv',rows)
    print(len(rows),'QRhi create calls,',sum(0<=r['from_measurement_ms']<30000 for r in rows),
        'during motion,',len(diagnose(row)),'long gaps')

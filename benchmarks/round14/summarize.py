"""Summarize one VulkanAnimatedEndurance log and optional process samples."""
import argparse
import csv
import math
from pathlib import Path


def rank(samples, p):
    if not samples:
        return ''
    return round(sorted(samples)[math.ceil(len(samples)*p/100)-1], 4)


def read(log):
    columns = ('n end render interval pick hit heap cache readback textures uploads visible '
               'models overlays triangles record finish gpu').split()
    frames = []
    with log.open(encoding='utf-8', errors='replace') as stream:
        for line in stream:
            if not line.startswith('frame,'):
                continue
            fields = line.strip().split(',')[1:]
            row = dict(zip(columns, map(float, fields), strict=True))
            if row['n'] != len(frames):
                raise ValueError(f'Frame gap at {len(frames)}')
            frames.append(row)
    return frames


def summarize(name, rows, memory):
    timed = [r for r in rows if r['n'] > 0]
    result = dict(run=name, count=len(rows), timed=len(timed),
                  cold_ms=round(rows[0]['render']/1e6, 4) if not rows[0]['n'] else '')
    for key in ('render', 'interval', 'pick', 'gpu'):
        values = [r[key]/(1 if key == 'gpu' else 1e6) for r in timed if r[key] >= 0]
        for p in (50, 95, 99, 100):
            result[f'{key}_p{p}_ms'] = rank(values, p)
    result['picks'] = sum(r['pick'] >= 0 for r in rows)
    result['depth_reads'] = sum(r['readback'] > 1920*1080*4 for r in rows)
    result['uploads'] = int(sum(r['uploads'] for r in rows))
    for key in ('render', 'interval'):
        for label, threshold in [('60hz', 1e9/60), ('30hz', 1e9/30), ('50ms', 50e6), ('100ms', 100e6)]:
            result[f'{key}_over_{label}'] = sum(r[key] > threshold for r in timed)
    for key in ('textures', 'heap', 'cache'):
        result[key+'_end'] = int(rows[-1][key])
    result['process_samples'] = len(memory)
    for key in ('dedicated_bytes', 'private_bytes', 'rss_bytes'):
        values = [int(s[key])/2**20 for s in memory if int(s[key]) >= 0]
        result[key.removesuffix('_bytes')+'_median_mib'] = rank(values, 50)
        result[key.removesuffix('_bytes')+'_peak_mib'] = rank(values, 100)
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('logs', nargs='+', type=Path)
    parser.add_argument('--minutes', action='store_true')
    parser.add_argument('--out', type=Path, required=True)
    opt = parser.parse_args()
    records = []
    for path in opt.logs:
        frames = read(path)
        if not frames:
            raise ValueError(f'No samples in {path}')
        memory = []
        counter = path.with_suffix('.memory.csv')
        if counter.exists():
            with counter.open(newline='') as stream:
                memory = list(csv.DictReader(stream))
        if not opt.minutes:
            records.append(summarize(path.stem, frames, memory))
            continue
        # Include the final in-flight frame in the last full minute.
        minutes = max(1, round(frames[-1]['end']/60e9))
        for i in range(minutes):
            end = math.inf if i+1 == minutes else 60*(i+1)
            rows = [r for r in frames if 60*i <= r['end']/1e9 < end]
            mem = [s for s in memory if 60*i <= float(s['elapsed_s']) < end]
            records.append(summarize(f'{path.stem}-{i+1}', rows, mem))
    with opt.out.open('w', newline='', encoding='ascii') as stream:
        writer = csv.DictWriter(stream, fieldnames=records[0].keys(), lineterminator='\n')
        writer.writeheader()
        writer.writerows(records)


if __name__ == '__main__':
    main()

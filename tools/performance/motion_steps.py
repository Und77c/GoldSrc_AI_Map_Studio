"""Estimate continuous wheel response from unique sampled poses on the 40-step replay."""
import argparse
from bisect import bisect_left, bisect_right
import csv
from pathlib import Path
import statistics
import math


def changes(path):
    if not (path / 'complete').exists():
        raise ValueError(f'Incomplete replay {path}')
    last = None
    with (path / 'display.csv').open() as f:
        for row in csv.DictReader(f):
            current = row['pixel_hash']
            if current != last:
                last = current
                yield float(row['present_ms']), current


def calibration(path):
    poses = [h for t, h in changes(path) if t < 1600]
    if len(set(poses[:41])) != 41 or poses[:41] != poses[40:81][::-1]:
        raise ValueError('Reference must have an uninterrupted symmetric first round trip')
    return poses[:41]


def match(poses, sent, observed):
    matches = []
    previous = -1
    for stamp, pose in observed:
        if stamp < sent[0] or stamp > sent[-1] + 40:
            continue
        if pose not in poses:
            raise ValueError('Pose outside the calibration set')
        candidates = [i for i in range(bisect_left(sent, stamp - 40), bisect_right(sent, stamp))
                      if poses[40 - abs((i+1) % 80 - 40)] == pose]
        # Close to a reversal the same pose can correspond to two inputs.
        if len(candidates) == 1 and candidates[0] > previous:
            previous = candidates[0]
            matches.append(stamp - sent[previous])
    return matches


def measure(path, poses):
    with (path / 'events.csv').open() as f:
        events = [r for r in csv.DictReader(f) if r['i'] != 'single']
    sent = [float(r['time_ms']) for r in events]
    if len(sent) % 80 or any(int(r['step']) != abs(int(events[0]['step'])) * (1 if i % 80 < 40 else -1)
                             for i, r in enumerate(events)):
        raise ValueError('Not a standard 40-step route')
    delays = sorted(match(poses, sent, changes(path)))
    return [path.name, len(sent), len(delays), statistics.median(delays), delays[math.ceil(.95 * len(delays))-1]]


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('output', type=Path)
    parser.add_argument('reference', type=Path)
    parser.add_argument('runs', type=Path, nargs='+')
    args = parser.parse_args()
    reference = calibration(args.reference)
    rows = [measure(p, reference) for p in args.runs]
    with args.output.open('x', newline='') as file:
        writer = csv.writer(file)
        writer.writerow(['run', 'sent', 'unique_matches', 'matched_p50_ms', 'matched_p95_ms'])
        writer.writerows(rows)

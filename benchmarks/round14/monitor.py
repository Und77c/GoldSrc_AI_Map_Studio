"""Run the opt-in GoogleTest and log its Windows GPU/CPU memory counters."""
import argparse
import csv
import os
from pathlib import Path
import subprocess
import time

import psutil
import win32pdh as pdh


def monitor(process, output):
    clock = time.monotonic()
    probe = psutil.Process(process.pid)
    query = pdh.OpenQuery()
    counters = []
    try:
        log = csv.writer(output)
        log.writerow(['elapsed_s', 'private_bytes', 'rss_bytes', 'dedicated_bytes'])
        while process.poll() is None:
            if not counters:
                paths = pdh.ExpandCounterPath(r'\GPU Process Memory(*)\Dedicated Usage')
                counters = [pdh.AddCounter(query, p) for p in paths if f'(pid_{process.pid}_' in p.lower()]
            usage = -1
            if counters:
                try:
                    pdh.CollectQueryData(query)
                    usage = sum(pdh.GetFormattedCounterValue(c, pdh.PDH_FMT_LARGE)[1] for c in counters)
                except pdh.error:
                    usage = -1
            try:
                info = probe.memory_info()
            except psutil.NoSuchProcess:
                break
            log.writerow([round(time.monotonic()-clock, 3), info.private, info.rss, usage])
            output.flush()
            try:
                process.wait(timeout=1)
            except subprocess.TimeoutExpired:
                pass
    finally:
        pdh.CloseQuery(query)


if __name__ == '__main__':
    args = argparse.ArgumentParser()
    args.add_argument('exe', type=Path)
    args.add_argument('name')
    args.add_argument('seconds', type=int)
    args.add_argument('--direct', action='store_true')
    opt = args.parse_args()
    root = Path(__file__).resolve().parents[2]
    qa = root/'build_qa/round14'
    env = dict(os.environ, QT_QPA_PLATFORM='windows', QT_FORCE_STDERR_LOGGING='1',
               QT_PLUGIN_PATH=str(root/'.deps/plugins'), GAMS_ENDURANCE_ASSETS=str(qa/'assets'),
               GAMS_ENDURANCE_SECONDS=str(opt.seconds))
    env.pop('GAMS_ENDURANCE_CYCLES', None)
    env.pop('GAMS_ENDURANCE_DIRECT', None)
    if opt.direct:
        env['GAMS_ENDURANCE_DIRECT'] = '1'
    with (qa/f'{opt.name}.log').open('xb') as log, (qa/f'{opt.name}.memory.csv').open('x', newline='') as data:
        with subprocess.Popen([opt.exe, '--gtest_filter=ViewPerformance.VulkanAnimatedEndurance'],
                              env=env, stdout=log, stderr=subprocess.STDOUT) as proc:
            monitor(proc, data)
            raise SystemExit(proc.wait())

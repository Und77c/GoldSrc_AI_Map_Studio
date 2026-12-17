"""Offscreen Vulkan scene changes in a private test process, no input or windows."""
import csv
import os
from pathlib import Path
import subprocess
import time

import psutil

root = Path('build_qa/round12')
if __name__ == '__main__':
    with (root/'soak.log').open('xb') as log, (root/'soak.csv').open('x',newline='') as data:
        writer=csv.writer(data)
        writer.writerow(['elapsed','private_bytes','working_set','handles'])
        env=dict(os.environ,GAMS_SOAK_SECONDS='1800',GAMS_QA_VULKAN_ONLY='1')
        with subprocess.Popen([root/'clean/gams_ui_tests.exe',
                '--gtest_filter=ViewPerformance.Round11SceneSwitchSoak'],
                stdout=log,stderr=subprocess.STDOUT,env=env) as child:
            now=time.perf_counter()
            process=psutil.Process(child.pid)
            while child.poll() is None:
                try:
                    mem=process.memory_info()
                    writer.writerow([round(time.perf_counter()-now,3),mem.private,mem.rss,process.num_handles()])
                    data.flush()
                except psutil.NoSuchProcess:
                    break
                try:
                    child.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    pass
            raise SystemExit(child.wait())

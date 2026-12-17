"""Measure changes in the desktop strip, never a process's internal FPS."""
import argparse
from collections import deque
import csv
import json
import statistics
from pathlib import Path

from PIL import Image, ImageChops
from viewport import metrics


def bursts(intervals):
    """Count gaps >1.5 steps of this 120 Hz replay, per process."""
    stamp = 0.
    recent = deque()
    count = streak = longest = peak = 0
    for gap in intervals:
        stamp += gap
        if gap <= 12.5:
            streak = 0
            continue
        count += 1
        streak += 1
        longest = max(longest, streak)
        while recent and stamp - recent[0] >= 1000:
            recent.popleft()
        recent.append(stamp)
        peak = max(peak, len(recent))
    return count, longest, peak


def desktop_changes(path, stop):
    previous = None
    changes = []
    observed = skipped = 0
    with (path / "display.csv").open() as f, (path / "display.csv.bgra").open("rb") as raw:
        for row in csv.DictReader(f):
            stamp = float(row["present_ms"])
            if 750 <= stamp < stop:
                observed += 1
                skipped += max(0, int(row["accumulated"]) - 1)
            img = Image.frombytes("RGB", (600, 4), raw.read(9600), "raw", "BGRX")
            if previous is None:
                previous = img
                continue
            r, g, b = ImageChops.difference(previous, img).split()
            hist = ImageChops.lighter(ImageChops.lighter(r, g), b).histogram()
            if sum(hist[5:]) >= 120:
                changes.append(stamp)
                previous = img
        if raw.read(1):
            raise ValueError("Mismatched pixel and timestamp records")
    return changes, observed, skipped


def first_second(times, sent):
    # Start at the first send and exclude the initial response from gap statistics.
    start = [t for t in times if sent <= t < sent + 1000]
    gaps = [b - a for a, b in zip(start, start[1:])]
    slow, streak, _ = bursts(gaps)
    return dict(first_change_ms=start[0] - sent if start else None, first_second_changes=len(start),
                first_second_slow=slow, first_second_streak=streak,
                first_second_max_ms=max(gaps, default=None))


def analyse(path, single_rows, interval_rows=None):
    if not (path / "complete").is_file():
        raise ValueError(f"{path} did not finish the replay")
    with (path / "events.csv").open() as f:
        events = list(csv.DictReader(f))
    singles = [float(r["time_ms"]) for r in events if r["i"] == "single"]
    motion = [float(r["time_ms"]) for r in events if r["i"] != "single"]
    stop = 750 + len(motion) * 1000 / 120
    if (path / "restarts").exists():
        raise ValueError("Use compare_starts.py for replays with idle periods")
    changes, observed, skipped = desktop_changes(path, stop)
    times = [t for t in changes if 750 <= t < stop]
    delays = [next((t - s for t in changes if s < t < s + 200), None) for s in singles]
    expected = 36 if (path / "phase-sweep").is_file() else 12
    if len(times) < 2 or len(delays) != expected or None in delays:
        raise ValueError(f"{path} incomplete motion or response {len(times)}, {delays}")
    # Exclude idle animations and unrelated changes around the single-step samples.
    if sum(t > singles[0] - 80 for t in changes) != len(singles):
        raise ValueError(f"{path} unexpected desktop changes during the isolated steps")
    for index, delay in enumerate(delays, start=1):
        single_rows.append((path.name, index, delay))
    intervals = [b - a for a, b in zip(times, times[1:])]
    if interval_rows is not None:
        interval_rows.extend((path.name, i, t) for i, t in enumerate(intervals, start=1))
    data = metrics([t * 1e6 for t in intervals])
    count, streak, peak = bursts(intervals)
    resources = json.loads((path / "resources.json").read_text())
    return dict(run=path.name, inputs=len(motion), captured=observed, skipped=skipped,
                input_late_max_ms=max(t - 750 - i * 1000 / 120 for i, t in enumerate(motion)),
                **data, single_n=len(delays), single_p50=statistics.median(delays),
                single_p95=sorted(delays)[(95 * len(delays) - 1) // 100], **resources,
                gaps_over_12_5=count, consecutive_gaps=streak, peak_gaps_1s=peak,
                **first_second(times, motion[0]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("runs", nargs="+", type=Path)
    parser.add_argument("--intervals", action="store_true", help="Also export individual motion intervals in ms")
    args = parser.parse_args()
    single_rows = []
    interval_rows = [] if args.intervals else None
    results = [analyse(path, single_rows, interval_rows) for path in args.runs]
    intervals_path = args.output.with_suffix(".intervals.csv")
    if args.intervals and intervals_path.exists():
        raise FileExistsError(intervals_path)
    singles_path = args.output.with_suffix(".singles.csv")
    if singles_path.exists():
        raise FileExistsError(singles_path)
    with args.output.open("x", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=results[0].keys())
        writer.writeheader()
        writer.writerows(results)
    with singles_path.open("x", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["run", "step", "response_ms"])
        writer.writerows(single_rows)
    if args.intervals:
        with intervals_path.open("x", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(["run", "index", "interval_ms"])
            writer.writerows(interval_rows)

"""Measure independent movement starts. Never include the rests in frame intervals."""
import argparse
import csv
import re
from pathlib import Path

from compare_display import desktop_changes, first_second


def starts(events, changes):
    if not events or len(events) % 160:
        raise ValueError("Expected two complete round trips per start")
    delta = abs(int(events[0]["step"]))
    for index in range(len(events) // 160):
        run = events[index * 160:(index + 1) * 160]
        origin = float(run[0]['planned_ms'])
        late = []
        for i, row in enumerate(run):
            if int(row["i"]) != index * 240 + i or int(row["step"]) != (delta if i % 80 < 40 else -delta):
                raise ValueError("Unexpected input sequence")
            planned = float(row["planned_ms"])
            if abs(planned - origin - i * 1000 / 120) > .001:
                raise ValueError("Unexpected input cadence")
            late.append(float(row["time_ms"]) - planned)
        if any(origin + 1500 <= t < origin + 1950 for t in changes):
            raise ValueError("Unexpected desktop change at rest")
        stats = first_second(changes, float(run[0]["time_ms"]))
        if stats["first_second_changes"] < 2:
            raise ValueError("Missing motion")
        yield dict(start=index + 1, planned_ms=round(origin, 3), input_late_max_ms=max(late), **stats)


def grid_windows(lines, clock):
    """Group slow grid paints by the two enclosing application present records."""
    previous = None
    windows, costs = [], []
    for line in lines:
        if line.startswith("present ") and "qpc=" in line:
            stamp = (float(line.split("qpc=")[1]) - clock) * 1000
            if previous is not None and costs:
                windows.append((previous, stamp, costs))
            costs, previous = [], stamp
        elif match := re.match(r"pane kind=[123] paint_us=([0-9]+)", line):
            if int(match[1]) >= 2000:
                costs.append(int(match[1]))
    if previous is None:
        raise ValueError("Missing application present records")
    return windows


def grid_stats(windows, sent):
    # If more than one window is affected, report the range covering them all.
    relevant = [(a, b, costs) for a, b, costs in windows if sent <= a < sent + 80]
    paints = [cost for _, _, costs in relevant for cost in costs]
    return dict(prior_present_offset_ms=round(relevant[0][0] - sent, 3) if relevant else None,
                next_present_offset_ms=round(relevant[-1][1] - sent, 3) if relevant else None,
                grid_paints_ge_2ms=len(paints), grid_trace_ms=sum(paints) / 1000)


def measure(path, trace=False):
    if not (path / "restarts").is_file() or not (path / "complete").is_file():
        raise ValueError(f"{path} is not a completed restart replay")
    with (path / "events.csv").open() as stream:
        events = [r for r in csv.DictReader(stream) if r["i"] != "single"]
    changes, _, skipped = desktop_changes(path, 750 + len(events) // 160 * 2000)
    if trace:
        clock = float((path / "clock.txt").read_text())
        with (path / "launch.log").open(encoding="utf8", errors="replace") as stream:
            windows = grid_windows(stream, clock)
    for i, row in enumerate(starts(events, changes)):
        if trace:
            row.update(grid_stats(windows, float(events[i * 160]["time_ms"])))
        yield dict(run=path.name, run_skipped=skipped, **row)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("runs", type=Path, nargs="+")
    parser.add_argument("--grid-trace", action="store_true", help="Include grid paints from --present-trace")
    args = parser.parse_args()
    results = [row for run in args.runs for row in measure(run, args.grid_trace)]
    with args.output.open("x", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=results[0].keys())
        writer.writeheader()
        writer.writerows(results)

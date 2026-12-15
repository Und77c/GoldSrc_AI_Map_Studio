"""Summarise opt-in AssistantAcceptance measurements without trimming outliers."""

import argparse
import json
import math
from pathlib import Path
from statistics import median


def stats_ns(samples):
    ordered = sorted(samples)
    return {
        "n": len(samples),
        "median_ms": median(ordered) / 1e6,
        "p95_ms": ordered[math.ceil(len(samples) * .95) - 1] / 1e6,
    }


def summarize(folder):
    data = {}
    if (folder / "feedback.json").exists():
        feedback = json.loads((folder / "feedback.json").read_bytes())
        memory = feedback.pop("privateBytes")
        data["feedback"] = {name: stats_ns(values) for name, values in feedback.items()}
        if memory and min(memory) > 0:
            data["privateMiB"] = [round(v / 2**20, 3) for v in memory]
    if (folder / "vulkan.json").exists():
        view = json.loads((folder / "vulkan.json").read_bytes())
        rounds = view.pop("rounds")
        if "Vulkan" not in view["device"] or len(rounds) != 6:
            raise ValueError("Expected six Vulkan rounds")
        for i, row in enumerate(rounds):
            if (row["active"] != bool(i % 2) or len(row["frames"]) < 1000 or len(row["picks"]) < 50
                    or row["selected"] != rounds[0]["selected"]):
                raise ValueError(f"Invalid round {i + 1}")
        measures = ["frames", "picks"]
        if all("withView" in row for row in rounds):
            measures.append("withView")
        for measure in measures:
            closed, active = (stats_ns([v for row in rounds if row["active"] == state for v in row[measure]])
                              for state in (False, True))
            delta = {k: round(100 * (active[k] / closed[k] - 1), 2) for k in ("median_ms", "p95_ms")}
            view[measure] = {"closed": closed, "active": active, "change_pct": delta,
                             "by_round": [stats_ns(row[measure]) for row in rounds]}
        data["viewport"] = view
    if not data:
        raise ValueError("Run the opt-in native tests first")
    return data


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    print(json.dumps(summarize(args.folder), indent=2, ensure_ascii=False))

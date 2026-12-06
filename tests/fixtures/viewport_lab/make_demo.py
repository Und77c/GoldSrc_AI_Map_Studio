"""Build the synthetic viewport exercise with an explicitly supplied local SDHLT toolset."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess


def obstacle(x, sloped=False):
    y0, y1, z0, z1 = -72, 32, 0, 88
    x1 = x + 12
    planes = [
        [(x,y0,z0),(x,y0+1,z0),(x,y0,z0+1)],
        [(x1,y0,z0),(x1,y0,z0+1),(x1,y0+1,z0)],
        [(x,y0,z0),(x,y0,z0+1),(x+1,y0,z0)],
        [(x,y1,z0),(x+1,y1,z0),(x,y1,z0+1)],
        [(x,y0,z0),(x+1,y0,z0),(x,y0+1,z0)],
        [(x,y0,z1),(x,y0+1,z1),(x+1,y0,z1-int(sloped))],
    ]
    axes = ["0 1 0", "0 1 0", "1 0 0", "1 0 0", "1 0 0", "1 0 0"]
    rows = []
    for i, points in enumerate(planes):
        coords = " ".join("( %d %d %d )" % p for p in points)
        v = "0 0 -1" if i < 4 else "0 -1 0"
        rows.append(f"{coords} GRID [ {axes[i]} 8 ] [ {v} 4 ] 0 1 1")
    return "{\n" + "\n".join(rows) + "\n}\n"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("tools", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    dest = args.output.resolve()
    dest.mkdir(parents=True, exist_ok=False)
    room = Path(__file__).resolve().parent.parent / "room"
    shutil.copyfile(room / "grid.wad", dest / "grid.wad")
    raw = (room / "room.map").read_text(encoding="ascii")
    end = raw.index('}\n{\n"classname" "info_player_start"')
    raw = raw[:end] + obstacle(8, True) + obstacle(64) + raw[end:]
    raw += '{\n"classname" "trigger_relay"\n"origin" "-48 -40 48"\n"target" "missing_demo_exit"\n}\n'
    (dest / "room.map").write_text(raw, encoding="ascii")
    # This polyline is an overlay exercise. The compiled room is sealed.
    (dest / "example.pts").write_text("-96 -64 20\n-48 -48 32\n8 -24 40\n64 -16 48\n", encoding="ascii")
    (dest / "project.gams").write_text(json.dumps({
        "schema_version":1, "map":"room.map", "bsp":"room.bsp", "wads":["grid.wad"], "rad":""
    }, indent=2), encoding="ascii")
    for stage, options in [("CSG", []), ("BSP", []), ("VIS", ["-full"]), ("RAD", [])]:
        exe = (args.tools / f"sdHL{stage}_x64.exe").resolve()
        with (dest / f"{stage}.log").open("wb") as log:
            subprocess.run([str(exe), "-threads", "2", *options, "room"], cwd=dest,
                           stdout=log, stderr=subprocess.STDOUT, check=True)
    for suffix in ("bsp", "prt"):
        if not (dest / f"room.{suffix}").stat().st_size:
            raise ValueError(f"Empty {suffix} output")


if __name__ == "__main__":
    main()

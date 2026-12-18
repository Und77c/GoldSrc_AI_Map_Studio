"""Generate a Valve 220 selection workload, never a playable or installed map."""
import argparse
from pathlib import Path


def box(i):
    x, y, z = (i % 208 - 104) * 32, (i // 208 % 176 - 88) * 32, i // 36608 * 128
    yield "{"
    for axis, uv in enumerate(("0 1 0 0 ] [ 0 0 -1", "1 0 0 0 ] [ 0 0 -1", "1 0 0 0 ] [ 0 -1 0")):
        for side in (0, 1):
            a = [x, y, z]
            a[axis] += side * (16 if axis != 2 else 16 + i % 5 * 8)
            b, c = a.copy(), a.copy()
            b[(axis + 1 + side) % 3] += 1
            c[(axis + 2 - side) % 3] += 1
            points = " ".join("( %d %d %d )" % tuple(p) for p in (a, b, c))
            yield f"{points} BLACK_HIDDEN [ {uv} 0 ] 0 1 1"
    yield "}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("count", type=int)
    parser.add_argument("--wad", type=Path)
    args = parser.parse_args()
    if not 1 <= args.count <= 585728:
        parser.error("choose 1..585728 brushes")
    folder = Path(__file__).resolve().parents[2] / "build_qa" / "brush_stress"
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / f"grid_{args.count}.map"
    with path.open("x", encoding="utf-8", newline="\n") as f:
        f.write('{\n"classname" "worldspawn"\n"mapversion" "220"\n')
        if args.wad:
            f.write(f'"wad" "{args.wad.resolve(strict=True).as_posix()}"\n')
        for i in range(args.count):
            f.write("\n".join(box(i)) + "\n")
        f.write("}\n")
    print(path)


if __name__ == "__main__":
    main()

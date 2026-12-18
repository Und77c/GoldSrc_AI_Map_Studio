"""Build synthetic MAPs under build_qa only. No compiler or game is involved."""
from functools import lru_cache
from pathlib import Path
import argparse
import math


@lru_cache(None)
def outline(sides):
    # Distinct primitive integer edge directions keep all 126 side planes
    # strictly convex even after parsing the MAP in a distant part of the grid.
    half = sorted(((x, y) for x in range(11) for y in range(-10, 11)
                   if (x or y > 0) and math.gcd(x, y) == 1),
                  key=lambda p: p[0]**2 + p[1]**2)[:sides//2]
    edges = sorted(half + [(-x, -y) for x, y in half], key=lambda p: math.atan2(p[1], p[0]))
    x = y = 0
    vertices = []
    for dx, dy in edges:
        vertices.append((x, y))
        x, y = x+dx, y+dy
    assert (x, y) == (0, 0) and len(vertices) == sides
    cx, cy = ((min(a)+max(a))//2 for a in zip(*vertices))
    return [(x-cx, y-cy) for x, y in vertices]


def prism(x, y, z, height, planes, scale):
    points = [(x+dx*scale, y+dy*scale) for dx, dy in outline(planes-2)]
    # Each side is vertical. Its three defining points can use Z=0 and 1
    # regardless of the cap heights, keeping the source below 768 MiB.
    walls = [b"(%d %d 0)(%d %d 1)(%d %d 0) SLATE 0 0 0 1 1\n" % (a+a+b)
             for a, b in zip(points, points[1:]+points[:1])]
    top = z+height
    return b"{\n"+b"".join(walls)+(
        b"(0 0 %d)(1 0 %d)(0 1 %d) SLATE 0 0 0 1 1\n"
        b"(0 0 %d)(0 1 %d)(1 0 %d) SLATE 0 0 0 1 1\n}\n"
        % (z, z, z, top, top, top))


def generate(kind, count):
    dense = kind == "prisms"
    full, width, pitch, scale = (128, 64, 352, 1) if dense else (6, 144, 160, 88)
    # Three entities and five fields. The box case has three more fields.
    available = 8388608 - (8 if dense else 11)
    limit = (available + full)//(full+1)
    if count == 0:
        count = limit
    if not 3 <= count <= limit:
        raise ValueError(f"Expected 3..{limit} brushes, or 0 for the limit")
    last = available-(count-1)*(full+1)-1 if count == limit else full
    assert 6 <= last <= full and last % 2 == 0
    folder = Path(__file__).resolve().parents[2]/"build_qa"/"round29"/"maps"
    folder.mkdir(parents=True, exist_ok=True)
    path = folder/f"{kind}_{count}_{(count-1)*full+last}.map"
    with path.open("xb") as f:
        f.write(b'{\n"classname" "worldspawn"\n')
        if not dense:
            f.write(b'"message" "Synthetic box stress"\n')
        f.write(prism(0, 0, -32, 32, full, scale))
        f.write(prism(0, -56000, -1600, 3200, full, 16 if dense else 3200))
        for i in range(count-2):
            x = (i % width-width//2)*pitch
            y = 512+(i//width % width)*pitch
            z = (i//(width*width))*128-32
            f.write(prism(x, y, z, 80, last if i == count-3 else full, scale))
        f.write(b'}\n{\n"classname" "info_player_start"\n"origin" "0 0 37"\n')
        if not dense:
            f.write(b'"angle" "0"\n')
        f.write(b'}\n{\n"classname" "light"\n"origin" "0 256 256"\n')
        if not dense:
            f.write(b'"_light" "255 255 255 200"\n')
        f.write(b'}\n')
    print(path, path.stat().st_size, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kind", choices=("prisms", "boxes"))
    parser.add_argument("counts", type=int, nargs="+")
    args = parser.parse_args()
    for n in args.counts:
        generate(args.kind, n)

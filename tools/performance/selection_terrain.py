"""Write a deterministic, editor-only Valve 220 terrain to the QA directory."""
import argparse
from math import cos, sin
from pathlib import Path


def vertex(i, j, columns, rows, step):
    z = round(48 + 16 * sin(i / 7) * cos(j / 5) + 8 * cos((i + j) / 3)
              + (i * 13 + j * 7) % 17 - 8)
    return ((i - columns // 2) * step, (j - rows // 2) * step, z)


def prism(a, b, c):
    def face(p, q, r, uv):
        points = " ".join("( %d %d %d )" % v for v in (p, q, r))
        return f"{points} GRID [ {uv} 0 ] 0 1 1"

    # The plane normals point into the solid. Adjacent prisms share
    # the same two heights on each common edge, even on a diagonal.
    lo = [(*v[:2], 0) for v in (a, b, c)]
    xy = "1 0 0 0 ] [ 0 -1 0"
    yield "{"
    yield face(*lo, xy)
    yield face(a, c, b, xy)
    for i, top in enumerate((a, b, c)):
        p, q = lo[i], lo[(i + 1) % 3]
        u = "1 0 0" if p[0] != q[0] else "0 1 0"
        yield face(p, top, q, u + " 0 ] [ 0 0 -1")
    yield "}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("count", nargs="?", type=int, choices=(41472, 100000), default=41472)
    count = parser.parse_args().count
    columns, rows, step = (250, 200, 16) if count == 100000 else (192, 108, 20)
    root = Path(__file__).resolve().parents[2]
    wad = (root / "tests/fixtures/room/grid.wad").resolve(strict=True)
    path = root / f"build_qa/brush_stress/terrain_{count}.map"
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("x", encoding="utf-8", newline="\n") as f:
        f.write('{\n"classname" "worldspawn"\n"mapversion" "220"\n')
        f.write(f'"wad" "{wad.as_posix()}"\n')
        for j in range(rows + 1):
            row = [vertex(i, j, columns, rows, step) for i in range(columns + 1)]
            if j == 0:
                previous = row
                continue
            for i in range(columns):
                a, b = previous[i], previous[i + 1]
                c, d = row[i + 1], row[i]
                for triangle in ((a, b, c), (a, c, d)):
                    f.write("\n".join(prism(*triangle)) + "\n")
            previous = row
        f.write("}\n")
    print(path)


if __name__ == "__main__":
    main()

"""Write the fixed 24 by 24 brush grid used by the native viewport benchmark."""

import argparse
from pathlib import Path


def write_grid(output: Path) -> None:
    with output.open("x", encoding="ascii", newline="\r\n") as stream:
        stream.write('{\n"classname" "worldspawn"\n')
        for column in range(24):
            for row in range(24):
                x, y = 64 * column - 2560, 64 * row - 2560
                right, back = x + 48, y + 48
                height = 16 + (11 * column + 13 * row) % 120
                planes = [
                    ((x,y,0), (x,y+1,0), (x,y,1)),
                    ((right,y,0), (right,y,1), (right,y+1,0)),
                    ((x,y,0), (x,y,1), (x+1,y,0)),
                    ((x,back,0), (x+1,back,0), (x,back,1)),
                    ((x,y,0), (x+1,y,0), (x,y+1,0)),
                    ((x,y,height), (x,y+1,height), (x+1,y,height)),
                ]
                stream.write("{\n")
                for plane in planes:
                    points = " ".join(f"( {a} {b} {c} )" for a, b, c in plane)
                    stream.write(f"{points} GRID_{(column + row) % 5} 0 0 0 1 1\n")
                stream.write("}\n")
        stream.write("}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    write_grid(parser.parse_args().output)

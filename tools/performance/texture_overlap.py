"""Generate a standalone Valve 220 viewport fixture in a new directory."""
import argparse
from pathlib import Path
import shutil
import struct


COLORS = {"HINT": (35, 95, 230), "AAATRIGGER": (235, 42, 142),
          "CLIP": (246, 124, 30), "SKIP": (53, 156, 95),
          "BEVEL": (168, 85, 196), "ORIGIN": (221, 210, 34),
          "PANEL": (165, 175, 190), "BRICK": (161, 84, 51)}


def wad():
    data = bytearray(12)
    entries = bytearray()
    for name, rgb in COLORS.items():
        pos = len(data)
        key = name.encode("ascii")
        data.extend(struct.pack("<16s6I", key, 32, 32, 40, 1064, 1320, 1384))
        for n in (32, 16, 8, 4):
            data.extend(int(x == 0 or y == 0) for y in range(n) for x in range(n))
        data.extend(struct.pack("<H", 256) + bytes(rgb) + bytes(c // 2 for c in rgb) + bytes(254*3+2))
        length = len(data) - pos
        entries.extend(struct.pack("<iiiBBH16s", pos, length, length, 0x43, 0, 0, key))
    struct.pack_into("<4sii", data, 0, b"WAD3", len(COLORS), len(data))
    return data + entries


def box(lo, hi, name, slope=False):
    yield "{"
    for axis, uv in enumerate(("0 1 0 0 ] [ 0 0 -1", "1 0 0 0 ] [ 0 0 -1", "1 0 0 0 ] [ 0 -1 0")):
        for side in (0, 1):
            a = list(lo)
            a[axis] = (lo, hi)[side][axis]
            b, c = a.copy(), a.copy()
            b[(axis+1+side) % 3] += 1
            c[(axis+2-side) % 3] += 1
            if slope:
                # Shear the whole convex box. Double the Z step for exact integer planes.
                for p in (a, b, c):
                    p[2] += p[2] - a[2]
                    p[0] += p[2] // 2
            pts = " ".join("( %d %d %d )" % tuple(p) for p in (a, b, c))
            tex = "SKIP" if name == "HINT" and (axis or side) else name
            yield f"{pts} {tex} [ {uv} 0 ] 0 1 1"
    yield "}"


def scene():
    yield '{\n"classname" "worldspawn"\n"mapversion" "220"\n"wad" "overlap.wad"'
    yield from box((600, -960, -512), (608, 960, 512), "PANEL")
    # Two partially coincident panels, ten independent layers behind them.
    for i in range(12):
        x = 128 + max(0, i-1)*28
        y = (-24, 24)[i] if i < 2 else 0
        yield from box((x, y-512, -320), (x+2, y+512, 320), list(COLORS)[i % 6])
    for i in range(4350):
        x, y, z = 720 + i//870*128, i%58*48-1392, i//58%15*48-360
        yield from box((x, y, z), (x+32, y+32, z+32), ("BRICK", "PANEL")[i % 2])
    yield "}"
    yield '{\n"classname" "env_sprite"\n"origin" "500 80 0"\n"model" "beacon.spr"\n}'
    yield '{\n"classname" "info_player_start"\n"origin" "-64 0 -32"\n"angle" "0"\n}'
    for i in range(173):
        yield f'{{\n"classname" "info_target"\n"origin" "560 {i%20*48-480} {i//20*48-192}"\n}}'


def solid_scene():
    yield '{\n"classname" "worldspawn"\n"mapversion" "220"\n"wad" "overlap.wad"'
    for lane in (0, 1152):
        for i in range(48):
            y, z = lane + 2*i, i*2
            yield from box((160, y-184, z-116), (164+i, y+184, z+116),
                           ("PANEL", "BRICK")[i % 2], slope=bool(lane))
    for i in range(12000):
        x, y, z = 480 + i//1200*96, i%80*48-1440, i//80%15*48-360
        yield from box((x, y, z), (x+32, y+32, z+32), ("BRICK", "PANEL")[i % 2])
    yield "}"


def mixed_scene():
    yield '{\n"classname" "worldspawn"\n"mapversion" "220"\n"wad" "overlap.wad"'
    for lane in (0, 1800):
        # Reverse document order between lanes. Opaque pixels own depth ties.
        for name in (("PANEL", "AAATRIGGER") if lane else ("AAATRIGGER", "PANEL")):
            y = lane + (60 if name == "AAATRIGGER" else 0)
            yield from box((384, y-580, -360), (396, y+580, 360), name, slope=bool(lane))
        # Visible through the exposed end of the trigger, with independent
        # stacks in front of the two sides of the wall.
        yield from box((700, lane-820, -480), (712, lane+820, 480), "BRICK")
        for i in range(10):
            x = 144 + 12*i
            y = lane + (-420 if i % 2 else 158)
            yield from box((x, y, -192), (x+4, y+262, 192),
                           ("HINT", "BEVEL", "ORIGIN", "CLIP", "SKIP")[i % 5], slope=i%3 == 0)
    for i in range(12000):
        x, y, z = 800 + i//1200*96, i%80*48-1024, i//80%15*48-360
        yield from box((x, y, z), (x+32, y+32, z+32), ("BRICK", "PANEL")[i % 2])
    yield "}"
    for lane in (0, 1800):
        for i in range(2048):
            x = (252, 536, 644, 752)[i//512]
            y = lane + i%32*20-310
            row = i//32 % 16
            z = (1 if row >= 8 else -1)*(100 + min(row, 15-row)*18)
            sprite = i % 4 == 0
            kind = "env_sprite" if sprite else "info_target"
            yield f'{{\n"classname" "{kind}"\n"origin" "{x} {y} {z}"'
            if sprite:
                yield '"model" "sprites/beacon.spr"\n"scale" "0.125"'
            elif i % 4 == 1:
                yield '"rendermode" "2"\n"renderamt" "144"'
            yield "}"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--solid", action="store_true", help="two lanes of coincident opaque panels")
    mode.add_argument("--mixed", action="store_true", help="mixed surfaces and 4096 point entities")
    args = parser.parse_args()
    out = args.directory
    out.mkdir(parents=True)
    (out / "overlap.wad").write_bytes(wad())
    generate = mixed_scene if args.mixed else solid_scene if args.solid else scene
    (out / "overlap.map").write_text("\n".join(generate())+"\n", encoding="ascii")
    if not args.solid:
        if args.mixed:
            out = out / "sprites"
            out.mkdir()
        shutil.copyfile(Path(__file__).resolve().parents[2] / "tests/fixtures/spr/beacon.spr", out / "beacon.spr")

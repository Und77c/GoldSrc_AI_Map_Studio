"""Create the synthetic Valve 220 relay station used by the assistant UI test."""

import argparse
from pathlib import Path
import shutil


def box(x0, y0, z0, x1, y1, z1, texture):
    assert x0 < x1 and y0 < y1 and z0 < z1
    a, b, c, d = (x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0)
    e, f, g, h = (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)
    faces = [
        (a, d, e, "0 1 0", "0 0 -1"), (b, f, c, "0 1 0", "0 0 -1"),
        (a, e, b, "1 0 0", "0 0 -1"), (d, c, h, "1 0 0", "0 0 -1"),
        (a, b, d, "1 0 0", "0 -1 0"), (e, h, f, "1 0 0", "0 -1 0"),
    ]
    lines = []
    for p, q, r, u, v in faces:
        points = " ".join("( %d %d %d )" % vertex for vertex in (p, q, r))
        lines.append(f"{points} {texture} [ {u} 0 ] [ {v} 0 ] 0 1 1")
    return "{\n" + "\n".join(lines) + "\n}"


def entity(classname, brushes=(), **fields):
    entries = [f'"{key}" "{value}"' for key, value in {"classname": classname, **fields}.items()]
    return "{\n" + "\n".join([*entries, *brushes]) + "\n}"


def station(entity_script=False):
    floor, wall, steel, stripe = "GRID", "BRICK_OXIDE", "GAMS_RELAY", "CAUTION_STRIP"
    world = [
        box(-800, -800, -32, 800, 800, 0, floor), box(-800, -800, 320, 800, 800, 352, steel),
        box(-800, -800, 0, -768, 800, 320, wall), box(768, -800, 0, 800, 800, 320, wall),
        box(-768, -800, 0, 768, -768, 320, wall), box(-768, 768, 0, 768, 800, 320, wall),
    ]
    # Nine connected bays, each opening topped by a lintel.
    for border in (-256, 256):
        for center in (-512, 0, 512):
            for start, end, base in ((-256, -80, 0), (-80, 80, 144), (80, 256, 0)):
                world.extend([
                    box(border-8, center+start, base, border+8, center+end, 320, wall),
                    box(center+start, border-8, base, center+end, border+8, 320, wall),
                ])
    # Central mezzanine, two 16-unit stair flights and four supports.
    for x in (-176, 144):
        for y in (-176, 144):
            world.append(box(x, y, 0, x+32, y+32, 112, steel))
    world.extend([
        box(-192, -192, 112, 192, -128, 128, stripe), box(-192, 128, 112, 192, 192, 128, stripe),
        box(-192, -128, 112, -128, 128, 128, steel), box(128, -128, 112, 192, 128, 128, steel),
    ])
    for step in range(8):
        x = -128 + step*32
        world.append(box(x, 48, 0, x+32, 112, (step+1)*16, floor))
        world.append(box(-x-32, -112, 0, -x, -48, (step+1)*16, floor))
    points = []
    for x in (-512, 0, 512):
        for y in (-512, 0, 512):
            tint = {0: "220 235 255 280", -512: "255 185 110 300", 512: "130 215 255 300"}[x]
            points.append(entity("light", origin=f"{x} {y} 264", _light=tint))
            if x or y:
                for i in range(3):
                    low = x-176+i*64
                    world.append(box(low, y+136, 0, low+48, y+184, 48+i*16, steel))
    mechanisms = [
        entity("func_door", [box(248, -592, 0, 264, -432, 144, stripe)],
               targetname="service_gate", angle="-1", speed="96", lip="8"),
        entity("func_button", [box(264, -648, 40, 276, -616, 72, steel)],
               target="service_sequence" if entity_script else "service_gate", angle="180", wait="2"),
        entity("trigger_teleport", [box(472, 480, 0, 552, 544, 96, stripe)], target="west_return"),
        entity("info_teleport_destination", targetname="west_return", origin="-512 -512 40", angle="90"),
        entity("info_player_start", origin="0 0 36" if entity_script else "0 0 -8", angle="45"),
    ]
    if entity_script:
        mechanisms.extend([
            entity("multi_manager", origin="336 -640 96", targetname="service_sequence",
                   **{"service_indicator": "0", "gate_delay": "0", "service_indicator#off": "2"}),
            entity("trigger_relay", origin="336 -608 96", targetname="gate_delay",
                   target="service_gate", delay="1", triggerstate="1"),
            entity("light", origin="312 -632 80", targetname="service_indicator",
                   _light="0 255 0 350", spawnflags="1"),
        ])
    return "\n".join(["// Synthetic relay station for offline assistant QA",
                      entity("worldspawn", world, mapversion="220", wad="grid.wad;workshop.wad",
                             message="Relay Atrium"), *points, *mechanisms]) + "\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--entity-script", action="store_true", help="Use the fixed spawn and scripted service gate.")
    args = parser.parse_args()
    output = args.output
    fixtures = Path(__file__).resolve().parents[1]
    name = "relay_atrium_scripted.map" if args.entity_script else "relay_atrium.map"
    with (output / name).open("x", encoding="ascii", newline="\n") as target:
        target.write(station(args.entity_script))
    for asset in (fixtures / "room/grid.wad", fixtures / "wad/workshop.wad"):
        with asset.open("rb") as src, (output / asset.name).open("xb") as dst:
            shutil.copyfileobj(src, dst)

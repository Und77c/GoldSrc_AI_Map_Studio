"""Generate new synthetic MDL/SPR inputs only in an empty QA directory."""
import math
from pathlib import Path
import struct
import sys

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / 'tests/fixtures/mdl'))
from make_fan import make


def signal(index):
    ramp = bytes(range(12, 252))
    mode = (1, 2, 3)[index % 3]
    data = bytearray(struct.pack('<4siiifiiifiH', b'IDSP', 2, 2, mode, 92, 128, 128, 32, 0, 0, 256))
    for k in range(256):
        data.extend((k, (k*3+index*11) % 256, (k*5+index*17) % 256) if k else (0, 0, 0))
    for i in range(32):
        w = 112 if i % 4 == 0 else 128
        data.extend(struct.pack('<5i', 0, -w//2, 64, w, 128))
        phase = (i+index)*math.pi/16
        for y in range(128):
            row = bytearray([255 if mode == 3 else 0])*w
            radius = int(math.sqrt(max(0, 52**2-(y-64)**2)))
            if radius:
                cx = w//2 + round(4*math.sin(phase+y/11))
                start = (i*7+y*2+index*5) % 128
                row[cx-radius:cx+radius] = ramp[start:start+radius*2]
            data.extend(row)
    return data


if __name__ == '__main__':
    assert make() == (root/'tests/fixtures/mdl/workshop_fan.mdl').read_bytes()
    out = root/'build_qa/round14/assets'
    out.mkdir(parents=True, exist_ok=False)
    for i in range(24):
        (out/f'm{i}.mdl').write_bytes(make(segments=48+i%5*4, blades=7+i%4, frames=33, fps=12+i))
    for i in range(48):
        (out/f's{i}.spr').write_bytes(signal(i))

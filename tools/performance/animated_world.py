"""Add the moving foreground to the synthetic MDL/SPR benchmark, never overwrite inputs."""
from pathlib import Path
import hashlib
import math
import shutil
import struct
import sys

from texture_overlap import box


def crowd(count, columns, sprites=True):
    rows = (count + columns - 1)//columns
    for sprite in (False, True):
        if sprite and not sprites:
            continue
        for j in range(count):
            x = 210 if sprite else 220
            y = (j%columns - (columns-1)/2 + (.25 if sprite else -.25))*295/columns
            z = 64 + (j//columns - (rows-1)/2 - (0 if sprite else .39))*162/rows
            fields = dict(classname='env_sprite' if sprite else 'cycler',
                          origin=f'{x} {y:.4f} {z:.4f}',
                          model=f's{j%48}.spr' if sprite else f'm{j%24}.mdl',
                          scale=f'{max(.01, (.024 if sprite else .056)*64/columns):.5f}')
            if sprite:
                fields.update(framerate=12+j%24, rendermode=2 if j%3 else 5, renderamt=100+j%156)
            else:
                fields.update(angle=150+j%61, skin=(j//24)%2)
            yield ('{\n' + ''.join(f'"{k}" "{v}"\n' for k,v in fields.items()) + '}\n').encode('ascii')


def textures():
    data, entries = bytearray(12), bytearray()

    def add(name, color, pattern):
        pos = len(data)
        key = name.encode('ascii')
        data.extend(struct.pack('<16s6I', key, 64, 64, 40, 4136, 5160, 5416))
        for size in (64, 32, 16, 8):
            data.extend(pattern(x*64//size, y*64//size) for y in range(size) for x in range(size))
        data.extend(struct.pack('<H', 256))
        data.extend(c*i//255 for i in range(256) for c in color)
        data.extend(bytes(2))
        length = len(data)-pos
        entries.extend(struct.pack('<iiiBBH16s', pos, length, length, 0x43, 0, 0, key))

    for i in range(10):
        phase = math.tau*i/10
        add(f'!WAVE{i}', (72, 205, 255), lambda x, y: int(
            146 + 52*math.sin(math.tau*(x+y*2)/64+phase) +
            42*math.cos(math.tau*(3*y-x)/64-phase+math.sin(math.tau*x/32))))
        add(f'+{i}BELT', (255, 189, 48),
            lambda x, y: 240 if (x+abs(y%16-8)-i*3.2)%16 < 8 else 50)
    for name, color in [('RAIL', (243, 98, 34)), ('GLAZING', (33, 57, 79)),
                        ('LIFT', (126, 228, 147)), ('FLASH', (240, 163, 79)),
                        ('BACK', (48, 89, 135))]:
        add(name, color, lambda x, y: 180 if x%16==0 or y%16==0 else 240)
    struct.pack_into('<4sii', data, 0, b'WAD3', len(entries)//32, len(data))
    return data + entries


def foreground(fleet=False):
    lines = []

    def entity(cls, name, brushes=(), **fields):
        lines.extend(['{', f'"classname" "{cls}"', f'"targetname" "{name}"'])
        lines.extend(f'"{k}" "{v}"' for k, v in fields.items())
        for lo, hi, texture in brushes:
            lines.extend(box(lo, hi, texture))
        lines.append('}')

    entity('func_water', 'qa_pool', [((51,-146,-10),(202,146,14),'!WAVE0')],
           rendermode=2, renderamt=205)
    entity('func_wall', 'qa_sign', [((164,-84,104),(168,84,115),'+0BELT')])
    panel = ((131,-13,78),(134,13,89))
    # First opaque fragment wins depth ties. The slow strobe reveals the backing panel.
    entity('func_wall', 'qa_flash', [(*panel,'FLASH')], rendermode=2, renderamt=255, renderfx=9)
    entity('func_wall', 'qa_back', [(*panel,'BACK')])
    cars = []
    for y in (-132,-107,-82):
        cars.append(((145,y,28),(157,y+22,42),'RAIL'))
        for dy in (3,12):
            cars.append(((144,y+dy,34),(145,y+dy+7,40),'GLAZING'))
    entity('func_train', 'qa_rail', cars, target='rail_a', speed=64)
    entity('func_train', 'qa_lift', [((122,54,33),(142,81,38),'LIFT'),
                                     ((122,54,38),(124,56,50),'LIFT'),
                                     ((122,79,38),(124,81,50),'LIFT')],
           target='lift_a', speed=32)
    for name, a, b in [('rail','150.5 -96 35','150.5 96 35'),
                       ('lift','132 67.5 41.5','132 67.5 89.5')]:
        entity('path_corner', name+'_a', target=name+'_b', origin=a)
        entity('path_corner', name+'_b', target=name+'_a', origin=b)
    if fleet:
        # Fifteen independent cells behind the original full-size pair.
        for i in range(1, 16):
            row, col = divmod(i-1, 5)
            y, z = -135+55*col, 18+34*row
            wagons = []
            for j in range(3):
                a = y+7*j
                wagons.extend([((184,a,z),(190,a+6,z+5),'RAIL'),
                               ((183,a+1,z+2),(184,a+5,z+4),'GLAZING')])
            for kind, parts, start, end in [
                ('rail', wagons, (186.5,y+10,z+2.5), (186.5,y+30,z+2.5)),
                ('lift', [((166,y+38,z),(182,y+54,z+4),'LIFT')],
                 (174,y+46,z+2), (174,y+46,z+22))
            ]:
                name = f'{kind}_{i}'
                entity('func_train', 'qa_'+name, parts, target=name+'_a', speed=16)
                for a, b, point in [('a','b',start), ('b','a',end)]:
                    entity('path_corner', name+'_'+a, target=name+'_'+b, origin=' '.join(map(str,point)))
            entity('func_wall', f'qa_sign_{i}', [((194,y,z+8),(196,y+39,z+13),'+0BELT')])
            panel = ((194,y+9,z+16),(196,y+30,z+23))
            entity('func_wall', f'qa_flash_{i}', [(*panel,'FLASH')], rendermode=2, renderamt=255, renderfx=9+i%3)
            entity('func_wall', f'qa_back_{i}', [(*panel,'BACK')])
    return ('\n'.join(lines)+'\n').encode('ascii')


if __name__ == '__main__':
    folder = Path(sys.argv[1]).resolve()
    qa = (Path(__file__).resolve().parents[2]/'build_qa').resolve()
    if not folder.is_relative_to(qa):
        raise ValueError('Use a dedicated build_qa fixture directory')
    src = qa/'round12/turbine'
    base = (src/'Abyss_empty.map').read_bytes()
    if hashlib.sha256(base).hexdigest() != 'c50f9f5ef02920119ffb5cb84b0a50964d4d07c089db91dcf57a683fa42e671d':
        raise ValueError('Unexpected base MAP')
    folder.mkdir(parents=True, exist_ok=False)
    shutil.copyfile(src/'lagoon.wad', folder/'lagoon.wad')
    for prefix, ext, count in [('s','spr',48), ('m','mdl',24)]:
        for j in range(count):
            name = f'{prefix}{j}.{ext}'
            shutil.copyfile(qa/'round14/assets'/name, folder/name)
    with (folder/'motion.wad').open('xb') as f:
        f.write(textures())
    for n, cols in [(2048,64), (4096,86), (8192,122), (16384,172)]:
        data = base + b''.join(crowd(n,cols))
        (folder/f'm{n}s{n}.map').write_bytes(data)
        if n >= 8192:
            with (folder/f'motion{n}.map').open('xb') as f:
                f.write(data.replace(b'"lagoon.wad"', b'"lagoon.wad;motion.wad"', 1))
                f.write(foreground())
            if '--fleet' in sys.argv[2:]:
                with (folder/f'fleet{n}.map').open('xb') as f:
                    f.write(data.replace(b'"lagoon.wad"', b'"lagoon.wad;motion.wad"', 1))
                    f.write(foreground(fleet=True))
    (folder/'m8192s0.map').write_bytes(base + b''.join(crowd(8192,122,False)))

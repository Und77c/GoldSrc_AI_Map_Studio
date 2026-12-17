"""Build GAMS' original two-bone workshop fan, a GoldSrc v10 studio fixture."""
import argparse
import math
from pathlib import Path
import struct


def make(*, segments=24, blades=5, frames=9, fps=8):
    data = bytearray(244)

    def alloc(size):
        data.extend(bytes(-len(data) % 4))
        offset = len(data)
        data.extend(bytes(size))
        return offset

    def put(at, fmt, *values):
        struct.pack_into('<' + fmt, data, at, *values)

    def name(at, text):
        raw = text.encode('ascii')
        data[at:at + len(raw)] = raw

    name(0, 'IDST')
    put(4, 'i', 10)
    name(8, 'workshop_fan')
    bounds = (-28, -28, 0, 28, 28, 66)
    put(88, '6f', *bounds)
    put(112, '6f', *bounds)
    bones = alloc(224)
    put(140, '2i', 2, bones)
    for i, (label, parent) in enumerate([('stand', -1), ('rotor', 0)]):
        p = bones + 112*i
        name(p, label)
        put(p+32, 'i', parent)
        put(p+40, '6i', *([-1]*6))
    put(bones+112+64, '3f', 5, 0, 36)
    put(bones+112+88+12, 'f', math.pi/180)
    seq = alloc(176)
    put(164, '2i', 1, seq)
    name(seq, 'spin')
    put(seq+32, 'fi', fps, 1)
    put(seq+56, 'i', frames)
    put(seq+96, '6f', *bounds)
    group = alloc(104)
    name(group, 'main')
    put(172, '2i', 1, group)
    anim = alloc(24)
    put(seq+120, '2i', 1, anim)
    rle = alloc(2+2*frames)
    put(anim+12+6, 'H', rle-(anim+12))
    put(rle, f'2B{frames}h', frames, frames, *(round(i*360/(frames-1)) for i in range(frames)))

    # Three independent indexed palettes include a lightly worn industrial finish.
    headers = alloc(3*80)
    put(180, '2i', 3, headers)
    materials = [('enamel.bmp',(28,105,107)), ('brass.bmp',(196,138,59)), ('iron.bmp',(69,78,87))]
    for i, (label, rgb) in enumerate(materials):
        p = headers+80*i
        name(p, label)
        pic = alloc(32*32+768)
        if not i: put(188, 'i', pic)
        put(p+68, '3i', 32, 32, pic)
        for y in range(32):
            for x in range(32):
                # Thin dark edge, diagonal machining lines and fine grain.
                shade = 9 if min(x,y,31-x,31-y) < 2 else 16 + ((x+2*y)//6) % 4
                data[pic+y*32+x] = shade + ((x*7+y*3)%3)
        for k in range(256):
            for axis, base in enumerate(rgb):
                data[pic+1024+3*k+axis] = min(255, int(base*(0.45+k/27)))
    skins = alloc(12)
    put(192, '3i', 3, 2, skins)
    put(skins, '6h', 0, 1, 2, 1, 0, 2)

    verts, bone_ids = [], []
    faces = [[], [], []]

    def face(points, material, bone=0):
        start = len(verts)
        verts.extend(points)
        bone_ids.extend([bone]*len(points))
        faces[material].append(list(range(start, start+len(points))))

    def block(a, b, material):
        corners = [(b[0] if k&1 else a[0], b[1] if k&2 else a[1], b[2] if k&4 else a[2]) for k in range(8)]
        for ids in ((0,4,6,2),(1,3,7,5),(0,1,5,4),(2,6,7,3),(0,2,3,1),(4,5,7,6)):
            face([corners[k] for k in ids], material)

    def wheel(x0, x1, outer, inner, material, bone, z):
        for i in range(segments):
            a, b = [2*math.pi*j/segments for j in (i, i+1)]
            def point(x, r, t):
                return (x, r*math.cos(t), z+r*math.sin(t))
            face([point(x1,inner,a),point(x1,outer,a),point(x1,outer,b),point(x1,inner,b)],material,bone)
            face([point(x0,outer,a),point(x0,outer,b),point(x1,outer,b),point(x1,outer,a)],material,bone)
            face([point(x0,inner,b),point(x0,outer,b),point(x0,outer,a),point(x0,inner,a)],material,bone)
            face([point(x0,inner,a),point(x1,inner,a),point(x1,inner,b),point(x0,inner,b)],material,bone)

    block((-11,-15,0),(10,15,4),2)
    block((-8,-12,4),(7,12,6),1)
    block((-7,-4,6),(-2,4,37),0)
    wheel(-5,1,26,24,0,0,36)
    wheel(1,2,26,24.8,1,0,36)
    for i in range(blades):
        angle = 2*math.pi*i/blades
        def blade(y,z):
            return (0,y*math.cos(angle)-z*math.sin(angle),y*math.sin(angle)+z*math.cos(angle))
        face([blade(3,-2),blade(10,-3),blade(21,1),blade(22,6),blade(16,7),blade(7,3)],0,1)
    wheel(-2,2,5,1,1,1,0)
    part = alloc(76)
    name(part, 'assembly')
    sub = alloc(112)
    put(204, '2i', 1, part)
    put(part+64, '3i', 1, 1, sub)
    name(sub, 'fan')
    bind = alloc(len(verts))
    data[bind:bind+len(verts)] = bytes(bone_ids)
    positions = alloc(12*len(verts))
    for i, point in enumerate(verts): put(positions+12*i, '3f', *point)
    norms = alloc(24)
    put(norms, '6f', 1,0,0,1,0,0)
    norm_bind = alloc(2)
    data[norm_bind+1] = 1
    mesh = alloc(60)
    put(sub+72, '8i', 3,mesh,len(verts),bind,positions,2,norm_bind,norms)
    for mat, polygons in enumerate(faces):
        stream = bytearray()
        count = 0
        for indices in polygons:
            stream.extend(struct.pack('<h', -len(indices)))
            for j, idx in enumerate(indices):
                s,t = [(0,0),(31,0),(31,31),(0,31),(0,22),(0,8)][j]
                stream.extend(struct.pack('<4h',idx,bone_ids[idx],s,t))
            count += len(indices)-2
        stream.extend(bytes(2))
        start = alloc(len(stream))
        data[start:start+len(stream)] = stream
        put(mesh+20*mat,'5i',count,start,mat,2,0)
    put(72,'i',len(data))
    return data


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    with args.output.open('xb') as stream:
        stream.write(make())

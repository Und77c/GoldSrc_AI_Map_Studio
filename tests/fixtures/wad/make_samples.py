"""Generate original indexed WAD3 fixtures and an independent SDK compiler input."""
import argparse
import math
from pathlib import Path
import struct


def palette():
    ramps = [(50,62,68),(106,120,122),(54,92,89),(73,147,133),(165,133,77),
             (220,170,68),(201,90,56),(166,186,173),(77,220,218),(212,225,188),
             (117,80,62),(155,99,78),(60,78,98),(109,135,158),(140,149,123),(190,181,161)]
    colors = [tuple(min(255, int(v*(0.40+i/17))) for v in ramp) for ramp in ramps for i in range(16)]
    colors[255] = (0,0,255)
    return colors


def panel(x, y):
    grain = ((x*17+y*37+(x*y)%13)%5)-2
    base = 32+9+grain
    rim = min(x,127-x,y,95-y)
    if rim < 3: return 2+rim*3
    if rim < 6: return 17+grain+7
    for cx,cy in [(10,10),(117,10),(10,85),(117,85)]:
        r=(x-cx)**2+(y-cy)**2
        if r<16: return 4 if abs(x-cx+y-cy)<2 else 71+grain
    if 17<=x<=110 and 14<=y<=50:
        if min(x-17,110-x,y-14,50-y)<2: return 65+(x+y)%4
        base=2+grain
        if 23<x<76 and 19<y<45:
            base=36 if x%8==0 or y%6==0 else 33
            wave=32+int(5*math.sin(x*.26)+3*math.sin(x*.61))
            if abs(y-wave)<=1: base=137
        if 81<x<105 and 20<y<45:
            base=(137 if y<28 else 88 if y<36 else 101) if x%5!=0 and y%3!=0 else 5
        return base
    if 17<=x<=77 and 55<=y<=78: return [6,5,18,27,23,19][(y-55)%6]+(1 if x%12==0 else 0)
    if 83<=x<=109 and 55<=y<=78:
        radius=math.hypot(x-96,y-66)
        if radius<10: return 4 if radius<7 else 72+grain
        return base
    if 18<x<110 and 82<y<88: return 87 if (x+y)%16<8 else 4
    return base


def tex(name,w,h,fn):
    data=bytearray(struct.pack('<16sII4I',name.encode(),w,h,0,0,0,0))
    for level in range(4):
        struct.pack_into('<I',data,24+level*4,len(data))
        pixels=bytearray(fn(x<<level,y<<level) for y in range(h>>level) for x in range(w>>level))
        # Known stored mip values let QA distinguish decoded levels from resampling.
        if name=='GAMS_RELAY': pixels[0]=15+level*16
        data.extend(pixels)
    data.extend(struct.pack('<H',256))
    data.extend(bytes(v for color in palette() for v in color))
    return data


def write_wad(path,entries):
    data=bytearray(12)
    directory=bytearray()
    for name,kind,payload in entries:
        data.extend(bytes(-len(data)%4))
        directory.extend(struct.pack('<iiiBB2x16s',len(data),len(payload),len(payload),kind,0,name.encode()))
        data.extend(payload)
    data.extend(bytes(-len(data)%4))
    struct.pack_into('<4sii',data,0,b'WAD3',len(entries),len(data))
    with path.open('xb') as f: f.write(data+directory)


def make(root):
    root.mkdir(parents=True,exist_ok=True)
    grid=lambda x,y: 255 if x%16>3 and y%16>3 else 22+(x+y)%5
    hazard=lambda x,y: 82+(x+y)%5 if ((x+y)//10)%2 else 3+(x*y)%3
    brick=lambda x,y: 5 if y%16<2 or (x+(y//16%2)*16)%32<2 else 166+(x*7+y*5)%6
    entries=[('GAMS_RELAY',128,96,panel),('{VENT_GRID',64,64,grid),('CAUTION_STRIP',128,32,hazard),
             ('BRICK_OXIDE',64,64,brick)]
    write_wad(root/'workshop.wad',[(n,0x43,tex(n,w,h,fn)) for n,w,h,fn in entries])
    write_wad(root/'alternate.wad',[('gams_relay',0x43,tex('gams_relay',32,16,hazard)),
                                     ('NOTES',0x42,b'GAMS test metadata')])
    # Windows indexed BMP, bottom-up rows, for the SDK makels / qlumpy round trip.
    bmpdir=root/'BMP'
    bmpdir.mkdir()
    w=h=16
    pixels=bytes(23 if x<8 and y<8 else 91 for y in reversed(range(h)) for x in range(w))
    pal=bytes(v for r,g,b in palette() for v in (b,g,r,0))
    offset=14+40+len(pal)
    with (bmpdir/'SDK_TILE.bmp').open('xb') as f:
        f.write(struct.pack('<2sIHHI',b'BM',offset+len(pixels),0,0,offset))
        f.write(struct.pack('<IiiHHIIiiII',40,w,h,1,8,0,len(pixels),0,0,256,0))
        f.write(pal+pixels)


if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('new_directory',type=Path)
    make(p.parse_args().new_directory)

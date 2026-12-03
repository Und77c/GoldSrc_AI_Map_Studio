"""Generate an original animated beacon and two SDK sprgen inputs in a new directory."""
from pathlib import Path
import math
import struct
import sys
root=Path(sys.argv[1])
root.mkdir(parents=True,exist_ok=False)
colors=[(0,0,0)]+[(min(255,20+i*3),min(255,30+i*2),min(255,40+i*2)) for i in range(1,64)]
colors += [(min(255,15+i*3),min(255,65+i*3),min(255,60+i*3)) for i in range(64)]
colors += [(min(255,75+i*3),min(255,25+i*3),min(255,20+i)) for i in range(64)]
colors += [(min(255,90+i*3),min(255,80+i*3),min(255,60+i*2)) for i in range(64)]
colors[255]=(0,0,255)
def pixels(t,w,h):
 out=bytearray()
 for y in range(h):
  for x in range(w):
   a,b=x-(w-1)/2,y-(h-1)/2
   radius=math.hypot(a,b);angle=(math.atan2(b,a)-t)%(2*math.pi)
   n=255
   if radius<min(w,h)*.46:
    n=14+int(radius)%4
    if radius>min(w,h)*.41:n=135+int((a-b+90)%18)
    elif abs(a)<.8 or abs(b)<.8 or int(radius)%7==0:n=73
    if radius<min(w,h)*.39 and angle<1.4:n=120-int(30*angle)
    if (a-7)**2+(b+6)**2<5:n=225
   out.append(n)
 return out
def frame(t,w,h):
 return struct.pack('<4i',-w//2,h//2,w,h)+pixels(t,w,h)
b=struct.pack('<4siiifiiifi',b'IDSP',2,2,3,46.,64,64,2,0.,0)
b+=struct.pack('<H',256)+bytes(v for rgb in colors for v in rgb)
b+=struct.pack('<i',0)+frame(0,64,64)
b+=struct.pack('<ii3f',1,3,.08,.20,.40)+frame(.8,64,64)+frame(1.6,48,48)+frame(2.4,64,64)
(root/'beacon.spr').write_bytes(b)
for t in range(2):
 w=h=32
 pal=bytes(v for r,g,b in colors for v in (b,g,r,0));offset=54+len(pal);data=pixels(t,w,h)
 header=struct.pack('<2sIHHI',b'BM',offset+w*h,0,0,offset)+struct.pack('<IiiHHIIiiII',40,w,h,1,8,0,w*h,0,0,256,0)
 (root/f'signal{t}.bmp').write_bytes(header+pal+b''.join(data[y*w:(y+1)*w] for y in reversed(range(h))))
(root/'signal.qc').write_text('$spritename sdk_signal\n$type vp_parallel\n$texture alphatest\n$load signal0.bmp\n$frame 0 0 32 32\n$load signal1.bmp\n$frame 0 0 32 32\n',encoding='ascii')

"""Prepare isolated QC, SMD and indexed BMP inputs for an existing GoldSrc studiomdl."""
from pathlib import Path
import struct
import sys

folder = Path(sys.argv[1])
folder.mkdir(parents=True, exist_ok=False)
(folder/'reference.qc').write_text('''$modelname "sdk_triangle.mdl"
$cd "."
$cdtexture "."
$scale 1
$body mesh "triangle"
$sequence slide "slide" fps 4 loop
''', encoding='ascii')
header = '''version 1
nodes
0 "root" -1
end
skeleton
time 0
0 0 0 0 0 0 0
'''
(folder/'triangle.smd').write_text(header+'''end
triangles
tile.bmp
0 0 0 0 1 0 0 0 0
0 0 16 0 1 0 0 1 0
0 0 0 16 1 0 0 0 1
end
''', encoding='ascii')
(folder/'slide.smd').write_text(header+'''time 1
0 0 0 8 0 0 0
time 2
0 0 0 0 0 0 0
end
''', encoding='ascii')
w = h = 16
pixels = bytes(1+((x//4+y//4)%2) for y in range(h) for x in range(w))
palette = bytearray(1024)
palette[4:12] = bytes([67, 131, 200, 0, 155, 103, 44, 0])
offset = 14+40+len(palette)
bmp = struct.pack('<2sIHHI',b'BM',offset+len(pixels),0,0,offset)
bmp += struct.pack('<IiiHHIIiiII',40,w,h,1,8,0,len(pixels),0,0,256,0)
(folder/'tile.bmp').write_bytes(bmp+palette+pixels)

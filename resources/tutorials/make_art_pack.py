"""Build the optional offline illustration pack from original, resolution-independent drawings.

Run with Python and Pillow. Pass the output path as the sole argument.
"""
import base64
import hashlib
import io
import json
import math
from pathlib import Path
import sys

from PIL import Image, ImageDraw, ImageFont

BG = "#101c26"
PANEL = "#223744"
EDGE = "#87a4af"
INK = "#edf4ed"
TEAL = "#6ce3cb"
AMBER = "#ffc875"
RED = "#ff8677"
BLUE = "#83c6fb"
SCALE = 2


class Drawing:
    def __init__(self):
        self.image = Image.new("RGB", (1920, 1080), BG)
        self.draw = ImageDraw.Draw(self.image)
        for x in range(24, 960, 32):
            for y in range(30, 540, 32):
                self.box(x, y, x + 1, y + 1, "#2a3b49")

    def box(self, x, y, x2, y2, fill=PANEL, border=None, width=2):
        self.draw.rectangle(tuple(round(v * SCALE) for v in (x, y, x2, y2)),
                            fill, border, width=width * SCALE)

    def line(self, points, color=INK, width=3):
        self.draw.line([(round(x * SCALE), round(y * SCALE)) for x, y in points],
                       color, width * SCALE, joint="curve")

    def oval(self, x, y, r, fill, border=None):
        self.draw.ellipse(tuple(round(v * SCALE) for v in (x-r, y-r, x+r, y+r)),
                          fill, border, width=2 * SCALE)

    def text(self, x, y, message, color=INK, size=19):
        self.draw.text((x * SCALE, y * SCALE), message, fill=color, font=font(size), anchor="mm")

    def arrow(self, a, b, color=TEAL):
        self.line([a, b], color, 4)
        angle = math.atan2(b[1]-a[1], b[0]-a[0])
        for delta in (-0.55, 0.55):
            self.line([b, (b[0]-16*math.cos(angle+delta), b[1]-16*math.sin(angle+delta))], color, 4)

    def node(self, x, y, name, accent=TEAL, width=180):
        self.box(x-width//2, y-35, x+width//2, y+35, PANEL, accent)
        self.text(x, y, name, accent)

    def wall(self, x, y, x2, y2):
        self.box(x, y, x2, y2, "#425969", EDGE)


def font(size):
    try:
        return ImageFont.truetype("DejaVuSans.ttf", size * SCALE)
    except OSError:
        return ImageFont.load_default(size=size * SCALE)


def room(d):
    d.wall(105, 90, 770, 115)
    d.wall(105, 90, 130, 425)
    d.wall(105, 400, 770, 425)
    d.wall(745, 90, 770, 218)
    d.wall(745, 259, 770, 425)


def geometry(d, key):
    if key == "leak":
        room(d)
        d.oval(240, 315, 13, TEAL)
        d.text(240, 352, "origin", TEAL)
        path = [(240,315), (375,286), (490,230), (620,236), (759,238), (861,183)]
        d.line(path, AMBER, 4)
        for x, y in path[1:-1]:
            d.oval(x, y, 5, AMBER)
        d.arrow(path[-2], path[-1], AMBER)
        d.text(842, 146, "void", AMBER)
    elif key == "convex":
        outline = [(72,108),(173,108),(173,309),(368,309),(368,405),(72,405),(72,108)]
        d.line(outline, EDGE, 6)
        d.line([(113,160),(318,360)], RED, 3)
        d.arrow((418,259),(502,259))
        d.box(546,108,652,405,"#23574f",TEAL)
        d.box(652,309,849,405,"#38566d",BLUE)
        d.text(600,256,"A",TEAL,30)
        d.text(750,358,"B",BLUE,30)
    elif key in ("visibility", "hint"):
        for offset in (0,465):
            x = 65+offset
            path = [(x,100),(x+330,100),(x+330,410),(x+222,410),(x+222,211),(x,211),(x,100)]
            d.line(path, EDGE, 8)
            d.oval(x+67,155,9,TEAL)
            d.arrow((x+78,155),(x+159,155))
            d.line([(x+67,155),(x+300,104)], AMBER,2)
            d.line([(x+67,155),(x+222,211)], AMBER,2)
            if offset:
                d.line([(x+222,211),(x+330,104)], BLUE,5)
                d.text(x+277,310,"B",BLUE,28)
                d.text(x+177,131,"A",TEAL,24)
        d.text(235,461,"BSP / VIS",EDGE)
        d.text(707,461,"HINT" if key == "hint" else "VIS · A / B",BLUE)
    elif key == "ladder":
        d.wall(230,92,265,435)
        d.wall(74,92,265,116)
        d.wall(265,411,831,435)
        for y in range(126,389,32):
            d.box(268,y,307,y+10,AMBER)
        d.box(310,102,374,410,"#214e4a",TEAL)
        d.arrow((347,361),(347,154))
        d.line([(380,234),(477,190),(549,190)],TEAL)
        d.text(670,190,"func_ladder",TEAL,24)
    elif key == "light":
        room(d)
        d.wall(745,217,770,260)
        for r, c in [(129,"#283d43"),(95,"#394a42"),(62,"#5c6044"),(30,"#b1a659")]:
            d.oval(435,249,r,c)
        d.oval(435,249,10,AMBER)
        d.text(582,249,"light",AMBER,26)
        d.text(451,466,"RAD",EDGE)


def flow(d, key):
    if key == "compile":
        for n, name in enumerate(("CSG","BSP","VIS","RAD")):
            x = 138+228*n
            d.node(x,260,name,(TEAL,BLUE,AMBER,INK)[n],144)
            if n < 3:
                d.arrow((x+83,260),(x+144,260))
        return
    if key == "door":
        d.node(191,257,"func_button",TEAL)
        d.arrow((301,257),(579,257))
        d.text(444,226,"target = hall_door",TEAL)
        d.wall(650,105,810,125)
        d.wall(650,399,810,419)
        d.box(697,132,757,276,"#635138",AMBER)
        d.arrow((731,294),(731,379),AMBER)
        d.text(725,455,"func_door",AMBER)
    elif key == "sequence":
        d.node(170,255,"multi_manager",TEAL,220)
        for y, title, timing in ((156,"light","0 s"),(350,"func_door","2 s")):
            d.line([(280,255),(390,255),(390,y)],EDGE)
            d.arrow((390,y),(603,y))
            d.text(503,y-31,timing,AMBER)
            d.node(730,y,title,AMBER)
    elif key == "interlock":
        for y, title in ((152,"switch_A"),(352,"switch_B")):
            d.node(155,y,title,TEAL)
            d.line([(245,y),(305,y),(305,252)],TEAL)
        d.arrow((305,252),(359,252))
        d.node(473,252,"multisource",BLUE)
        d.arrow((577,252),(698,252),AMBER)
        d.text(637,217,"master",AMBER,16)
        d.node(799,252,"func_door",AMBER)
    elif key == "relight":
        for x, name in [(164,"BSP"),(465,"onlyents"),(769,"RAD")]:
            d.node(x,244,name,TEAL)
        d.arrow((265,244),(355,244))
        d.arrow((565,244),(656,244))
        d.text(465,315,"light",AMBER)
        d.text(769,315,"lightmap",AMBER)
    elif key == "vehicle":
        d.box(122,119,842,409,PANEL,EDGE)
        d.box(281,172,604,352,"#345969",BLUE)
        d.box(305,198,401,327,"#33564f",TEAL)
        for x in (310,522):
            for y in (156,340):
                d.box(x,y,x+54,y+28,EDGE)
        d.arrow((619,265),(786,265))
        d.text(354,258,"controls",INK,16)
        d.text(461,456,"func_vehicle",TEAL)
    elif key == "sprite":
        d.box(382,106,578,356,None,EDGE)
        d.box(471,237,489,358,AMBER)
        for x,y,r in [(480,164,52),(448,216,41),(519,213,43)]:
            d.oval(x,y,r,"#3b7d6d")
        for x in (196,764):
            d.oval(x,375,12,BLUE)
            d.arrow((x,350),(372 if x<480 else 588,242),BLUE)
        d.text(480,426,"env_sprite",TEAL,24)
    elif key == "sound":
        for r in (158,123,88,53):
            d.oval(270,259,r,None,EDGE)
        d.oval(270,259,23,TEAL)
        d.arrow((450,260),(543,260))
        d.node(718,260,"ambient_generic",TEAL,278)
        d.text(706,327,"ambience/fan.wav",EDGE,17)


def tiles(d, x, y, w, h):
    for row in range(0,h,28):
        for col in range(-40 if (row//28)%2 else 0,w,80):
            l, r = max(0,col), min(w,col+76)
            if r > l:
                d.box(x+l,y+row,x+r,y+min(h,row+25),"#97715c", "#bd9b7c",1)


def material(d, key):
    if key == "wad":
        tiles(d,94,148,230,224)
        d.text(210,412,"PNG",AMBER)
        d.arrow((348,258),(418,258))
        d.node(505,258,"WAD",TEAL,140)
        d.arrow((595,258),(653,258))
        tiles(d,674,158,200,196)
        d.text(770,412,"BSP",BLUE)
    elif key == "mask":
        for x, bg in [(77,"#485566"),(538,"#70889a")]:
            d.box(x,107,x+330,417,bg,EDGE)
            for i in range(0,331,55):
                d.line([(x+i,107),(x+i,417)],AMBER,8)
            for y in range(134,417,55):
                d.line([(x,y),(x+330,y)],AMBER,8)
        d.arrow((425,263),(513,263))
        d.text(240,460,"PNG / alpha",EDGE)
        d.text(701,460,"{FENCE",AMBER)
    elif key == "additive":
        for x,bg in [(225,(17,24,37)),(718,(80,112,137))]:
            d.box(x-174,112,x+174,407,bg,EDGE)
            for r in range(113,0,-1):
                power=(1-r/113)**2
                color=tuple(min(255,int(v+t*power)) for v,t in zip(bg,(245,152,38)))
                d.oval(x,260,r,color)
        d.text(475,260,"+",AMBER,36)
    elif key in ("animation","toggle"):
        states = ["+0lamp","+1lamp","+2lamp"] if key=="animation" else ["+0panel","+Apanel"]
        for n,name in enumerate(states):
            x = (175+305*n) if key=="animation" else (270+420*n)
            d.box(x-96,143,x+96,346,PANEL,EDGE)
            d.oval(x,244,60,("#61503e","#bb8541","#ffd677")[n],AMBER)
            d.oval(x,244,37,("#57493b","#f1a846","#fff1ab")[n])
            d.text(x,393,name,AMBER,22)
            if n+1<len(states):
                d.arrow((x+111,245),(x+(181 if key=="animation" else 296),245))
    elif key == "water":
        for row in range(2):
            for col in range(2):
                x, y = 235+col*245, 76+row*171
                d.box(x,y,x+245,y+171,"#16485d",BLUE)
                for n in range(1,6):
                    points=[(x+i,y+n*26+8*math.sin(i*2*math.pi/245+n)) for i in range(246)]
                    d.line(points,("#59a7b6","#72c4c0")[n%2],2)
        d.text(480,465,"!pool",TEAL,25)
    elif key == "conveyor":
        d.box(100,199,851,311,PANEL,EDGE)
        for x in range(125,800,88):
            d.line([(x,217),(x+30,255),(x,293)],AMBER,9)
        for x in (158,793):
            d.oval(x,339,25,PANEL,EDGE)
        d.arrow((244,149),(719,149))
        d.text(480,412,"scrollbelt  /  func_conveyor",TEAL)
    elif key == "sky":
        for col,row,tag in ((1,0,"up"),(0,1,"lf"),(1,1,"ft"),(2,1,"rt"),(3,1,"bk"),(1,2,"dn")):
            x,y=227+col*126,82+row*126
            d.box(x,y,x+125,y+125,"#294c66" if row<2 else PANEL,BLUE)
            if row==1:
                d.line([(x,y+77),(x+125,y+77)],TEAL,3)
            d.text(x+62,y+48,tag,INK,24)
    elif key == "detail":
        tiles(d,72,170,200,168)
        d.text(320,253,"+",AMBER,33)
        d.box(373,170,570,338,"#808080")
        for x in range(376,569,7):
            d.line([(x,174),(x,335)],"#989898",2)
        d.arrow((593,253),(651,253))
        tiles(d,682,170,200,168)
        for x in range(685,878,7):
            d.line([(x,174),(x,335)],"#9d7d68",1)
        d.text(175,390,"WAD",AMBER)
        d.text(470,390,"TGA",EDGE)
        d.text(784,390,"detail",TEAL)


def main(target):
    diagrams = {}
    groups = [(geometry, "leak convex visibility hint ladder light"),
              (flow, "compile door sequence interlock sound sprite relight vehicle"),
              (material, "wad mask additive animation toggle water conveyor sky detail")]
    for paint, keys in groups:
        for key in keys.split():
            drawing = Drawing()
            paint(drawing, key)
            encoded = io.BytesIO()
            drawing.image.save(encoded, format="PNG", optimize=True)
            diagrams[key] = base64.b64encode(encoded.getvalue()).decode("ascii")
    payload = json.dumps({"version": 1, "images": diagrams}, separators=(",", ":")).encode()
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(payload)
    print(len(payload), hashlib.sha256(payload).hexdigest())


if __name__ == "__main__":
    main(Path(sys.argv[1]))

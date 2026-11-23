#!/usr/bin/env python3
"""Build original, reproducible NorthStar weather sprites (NO extracted game art).
Run from the repository root; no Pillow, graphics SDK or external binaries.
The RGBA8 assets are the runtime sources; PNG files are editorial previews.
"""
from __future__ import annotations
import argparse
import math
from pathlib import Path
import struct
import zlib

CELL=96
BANDS=(0.12,0.24,0.40,0.58,0.78,1.0)
WIDTH=CELL*len(BANDS)
HEIGHT=CELL
ROOT=Path(__file__).resolve().parents[1]/"engine/northstarcpp/resources/sharedAssets"
DIR=ROOT/"textures/vfx/weather"
COLORS={
    "rain_streak":(164,194,234),
    "snow_crystal":(241,249,255),
    "rain_splash":(181,209,239),
    "puddle_ripple":(172,199,226),
    "fog_wisp":(174,187,201),
    "wet_surface":(35,45,54),
    "snow_ground":(232,241,249),
}

def gauss(x:float,scale:float)->float:
    return math.exp(-x*x*scale)

def profile(kind:str,u:float,v:float)->float:
    r=math.hypot(u,v)
    if kind=="rain_streak":
        # A translucent droplet trail with a slightly brighter leading bead.
        ribbon=gauss(u+0.018*math.sin(v*4),195)*gauss(v+0.08,2.9)
        bead=gauss(u,105)*gauss(v-0.69,42)
        return min(1.,ribbon*.92+bead*.45)
    if kind=="snow_crystal":
        # Six crystalline spokes and their branches, with a diffused core.
        a=math.atan2(v,u)
        spoke=gauss(math.sin(3*a),115)*gauss(r-.42,5.4)
        branch=gauss(math.sin(6*a+1.5*r),44)*gauss(r-.37,15.)
        center=gauss(r,30.)
        return min(1.,center*.82+spoke*.77+branch*.34)
    if kind=="rain_splash":
        # Surface crown, asymmetric upward droplets and a soft base.
        arc=gauss(r-.63,110)*max(0.,v+.34)
        lips=(gauss(u-.52,95)+gauss(u+.49,115))*gauss(v+.01,4.)
        base=gauss(u,2.6)*gauss(v+.73,57)
        droplets=0.
        for x,y,s in ((-.57,.53,47),(-.22,.80,65),(.24,.71,48),(.70,.48,58)):
            droplets+=gauss(u-x,s)*gauss(v-y,s)
        return min(1.,.65*arc+.55*lips+.8*base+.70*droplets)
    if kind=="puddle_ripple":
        # Two interference rings, softly faded at the edge.
        angle=math.atan2(v,u)
        warped=r*(1+.023*math.sin(9*angle)+.012*math.cos(14*angle))
        outer=gauss(warped-.61,460)
        inner=gauss(warped-.34,680)
        return min(1.,outer*.72+inner*.32)*gauss(max(0.,r-.72),25)
    if kind=="wet_surface":
        grain=(.5+.5*math.sin(u*22.+v*17.))*(.5+.5*math.cos(u*13.-v*19.))
        edge=math.exp(-2.3*(r**4))
        return min(1.,(.74+.26*grain)*edge)
    if kind=="snow_ground":
        granules=(.5+.5*math.sin(u*27.+v*29.))*(.5+.5*math.sin(u*41.-v*23.))
        return min(1.,(.77+.23*granules)*math.exp(-2.7*(r**4)))
    if kind=="fog_wisp":
        drift=math.sin(u*7.2+v*5.4)*math.sin(u*4.5-v*8.2)
        folds=.5+.5*math.sin(u*14.6-v*7.3)
        return gauss(r,2.45)*(.42+.27*drift+.23*folds)
    raise ValueError(kind)

def to_byte(x:float)->int:
    return int(min(255.,max(0.,x*255.+.5)))

def encode_png(width:int,height:int,bytes_rgba:bytes)->bytes:
    def chunk(tag:bytes,data:bytes)->bytes:
        return struct.pack(">I",len(data))+tag+data+struct.pack(">I",zlib.crc32(tag+data)&0xffffffff)
    row=width*4
    scan=b"".join(b"\x00"+bytes_rgba[y*row:(y+1)*row] for y in range(height))
    return (b"\x89PNG\r\n\x1a\n"
        +chunk(b"IHDR",struct.pack(">IIBBBBB",width,height,8,6,0,0,0))
        +chunk(b"IDAT",zlib.compress(scan,9))
        +chunk(b"IEND",b""))

def build(kind:str)->bytes:
    color=COLORS[kind]
    out=bytearray(WIDTH*HEIGHT*4)
    for y in range(CELL):
        v=1.-2.*(y+.5)/CELL
        for x in range(CELL):
            u=2.*(x+.5)/CELL-1.
            form=profile(kind,u,v)
            # Hard alpha-zero border prevents linear-filter edge repetition.
            form*=min(1.,max(0.,(1.-math.hypot(u,v))*10.))
            for band,weight in enumerate(BANDS):
                i=((y*WIDTH)+(band*CELL+x))*4
                out[i]=color[0];out[i+1]=color[1];out[i+2]=color[2]
                out[i+3]=to_byte(form*weight)
    return bytes(out)

def main()->None:
    parser=argparse.ArgumentParser()
    parser.add_argument("--verify",action="store_true")
    args=parser.parse_args()
    if not args.verify:DIR.mkdir(parents=True,exist_ok=True)
    for kind in COLORS:
        data=build(kind)
        paths=((DIR/(kind+".rgba8"),data),
               (DIR/(kind+".png"),encode_png(WIDTH,HEIGHT,data)))
        for path,blob in paths:
            if args.verify:
                if not path.exists() or path.read_bytes()!=blob:
                    raise SystemExit(f"FAIL generated weather asset: {path}")
            else:path.write_bytes(blob)
        print(kind, "verified" if args.verify else "generated", f"{WIDTH}x{HEIGHT}")
    manifest=DIR/"weather_atlases.xml"
    lines=['<?xml version="1.0" encoding="utf-8"?>',
        '<WeatherAtlases version="1" format="RGBA8" width="576" height="96" bands="6"',
        '  origin="NorthStarCpp-original-procedural-no-third-party-assets">']
    for name in COLORS:
        lines.append(f'  <Atlas id="{name}" runtime="{name}.rgba8" preview="{name}.png"/>')
    lines.append('</WeatherAtlases>')
    xml="\n".join(lines)+"\n"
    if args.verify:
        if not manifest.exists() or manifest.read_text("utf8")!=xml:
            raise SystemExit("FAIL generated weather atlas manifest")
    else:manifest.write_text(xml,"utf8",newline="\n")
    print("PASS NorthStar procedural weather sprite asset pack")

if __name__=="__main__":main()

"""Geometry-based socket QA for actual NorthStar pistol.ydd.
No mutations: reports nearest vertices and geometry bounds, checks that
authored origin refers to a real local location, not a world ejection offset.
"""
from __future__ import annotations
from pathlib import Path
import struct,zlib,math,re,json
ROOT=Path(__file__).resolve().parents[1]
YDD=ROOT/"engine/northstarcpp/resources/sharedAssets/models/weapon/pistol/pistol.ydd"
FP=ROOT.parent/"Projects/NorthStarFirstPersonPlatform/assets/scripts/playerConfig.js"
raw=YDD.read_bytes()
assert raw[:4]==b"NEF8", "Not NEF8 weapon mesh"
compressed,expanded=struct.unpack_from("<QQ",raw,16)
body=zlib.decompress(raw[-compressed:],-15)
assert len(body)==expanded
kind=struct.unpack_from("<I",body,0)[0]
assert kind in (4,5)
strings,_,geometry=struct.unpack_from("<QQQ",body,16)
count,version=struct.unpack_from("<II",body,geometry)
assert version==1 and 1<=count<=100
cursor=geometry+72
parts=[]
for i in range(count):
    ref,material,nv,ni=struct.unpack_from("<4I",body,cursor)
    origin=cursor+(52 if kind==5 else 48)
    name=body[strings+ref:body.index(bytes([0]),strings+ref)].decode()
    points=[struct.unpack_from("<3f",body,origin+j*32) for j in range(nv)]
    parts.append((name,points))
    cursor=origin+nv*80+ni*4
assert cursor==len(body)
slide=parts[0][1]+parts[1][1]
all_points=[x for _,p in parts for x in p]
lo=[min(p[i] for p in slide) for i in range(3)]
hi=[max(p[i] for p in slide) for i in range(3)]
def neighbor(pt,points=slide):
    return min(math.dist(pt,p) for p in points)
def by_part(pt):
    return sorted([(round(neighbor(pt,p),5),name)
                   for name,p in parts if p],key=lambda x:x[0])[:2]
config=FP.read_text("utf-8")
def configured(name):
    pattern=rf"\\b{name}:\\s*{{\\s*x:\\s*([-+.\\d]+)\\s*,\\s*y:\\s*([-+.\\d]+)\\s*,\\s*z:\\s*([-+.\\d]+)"
    match=re.search(pattern.replace(chr(92)*2,chr(92)),config)
    if not match:raise RuntimeError("Missing socket: "+name)
    return tuple(float(x) for x in match.groups())
ejection=configured("ejectionLocal")
muzzle=configured("muzzleLocal")
print("pistol local bounds",[[round(a,5),round(b,5)] for a,b in zip(lo,hi)])
print("configured ejection",ejection,"slide vertex distance m",round(neighbor(ejection),5),
      "near",by_part(ejection))
print("configured muzzle",muzzle,"slide vertex distance m",round(neighbor(muzzle),5),
      "near",by_part(muzzle))
for xyz in [(0.012,0.083,0.100),(0.013,0.077,0.110),
            (0.011,0.085,0.095),(0.011,0.079,0.097),
            (0.012,0.083,0.126)]:
    print("candidate ejection",xyz,"nearest m",round(neighbor(xyz),5),
          "near",by_part(xyz))
if any(not math.isfinite(x) for x in (*ejection,*muzzle)):raise RuntimeError("Nonfinite socket")
if abs(ejection[0])>hi[0]+.005 or ejection[0]<lo[0]-.005 or neighbor(ejection)>.012:
    raise RuntimeError("Ejection socket outside pistol geometry")
if abs(muzzle[0])>.006 or abs(muzzle[2]-hi[2])>.013 or neighbor(muzzle)>.016:
    raise RuntimeError("Muzzle socket outside barrel geometry")
# All projects use the same physical sockets: no per-project divergence.
for path in (ROOT.parent/"Projects/AbbyPistolDemo/assets/scripts/playerConfig.js",
             ROOT/"tools/templates/abby_pistol_demo/scripts/playerConfig.js"):
    config=path.read_text("utf-8")
    if configured("ejectionLocal")!=ejection or configured("muzzleLocal")!=muzzle:
        raise RuntimeError("Divergent weapon sockets: "+str(path))
print("PASS actual pistol.YDD socket geometry: muzzle and ejection "
      "(three project configurations)")

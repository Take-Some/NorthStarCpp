from pathlib import Path
import struct, zlib, math, sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from tools.qa.import_cp77_humanoid_rigs import decode
ROOT=Path(__file__).resolve().parents[1]
SH=ROOT/"engine/northstarcpp/resources/sharedAssets"
joint=decode((SH/"characters/humanoid/skeletons/female_base.ymt").read_bytes()).findall("./Skeleton/Joint")
joint_names=[x.get("name") for x in joint]
base=SH/"characters/humanoid/variants/female_urban_01/animations"
def vecdata(clip):
    blob=(base/(clip+".ycd")).read_bytes()
    raw=zlib.decompress(blob[-struct.unpack_from("<Q",blob,16)[0]:],-15)
    count,frames=struct.unpack_from("<II",raw,64)
    offset=struct.unpack_from("<Q",raw,88)[0]
    keys=struct.unpack_from(f"<{count}I",raw,offset)
    def frame(i):
        return [struct.unpack_from("<10f",raw,offset+4*count+(i*count+j)*40) for j in range(count)]
    return count,frames,keys,frame
def angle(a,b):
    q1=a[3:7];q2=b[3:7];dot=sum(x*y for x,y in zip(q1,q2))
    return 2*math.degrees(math.acos(min(1,max(-1,abs(dot)))))
all_samples={}
for name in ("pistol_aim","pistol_fingers","pistol_range_aim","pistol_reload_body"):
    count,n,keys,f=vecdata(name)
    a=f(0);mid=f(n//2)
    print(name,"frames",n,"count",count,"keyed",sum(bool(k) for k in keys),"nonzero",sum(v!=0 for v in keys))
    for part in ("RightHand","LeftHand","RightIndex","LeftIndex","RightThumb","LeftThumb","RightMiddle","LeftMiddle"):
        matched=[(j,v) for j,v in enumerate(joint_names) if part.lower() in v.lower()]
        for j,jn in matched[:4]:
            print("  ",jn,"k",keys[j],"f0 quaternion",*(round(z,3) for z in a[j][3:7]),
                  "half delta",round(angle(a[j],mid[j]),1))
    all_samples[name]=a
print("MATCHED_CLIP_HAND_ROTATION_DELTA (pistol_fingers vs pistol_aim)")
for j,jn in enumerate(joint_names):
    if "hand" in jn.lower() and any(z in jn.lower() for z in ("thumb","index","middle","ring","pinky")):
        print(jn,round(angle(all_samples["pistol_aim"][j],all_samples["pistol_fingers"][j]),1))

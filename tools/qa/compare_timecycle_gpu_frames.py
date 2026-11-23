"""Compare Vulkan and D3D12 P6 GPU sky captures; diagnostic only."""
import json, math, re
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
CAPTURES=ROOT/"out/qa/sky_frames"
DEST=ROOT/"out/qa/timecycle_nightcity/gpu_visual_parity.json"
def read(path):
    p=path.read_bytes()
    m=re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s",p)
    if not m:raise ValueError("Bad PPM "+str(path))
    size=tuple(map(int,m.groups()))
    data=p[m.end():]
    if len(data)!=size[0]*size[1]*3:raise ValueError("Truncated PPM")
    return size,data
def compare(a,b):
    n=len(a)//3
    ma=mb=aa=bb=ab=delta=0.0
    for i in range(0,len(a),3):
        x=.2126*a[i]+.7152*a[i+1]+.0722*a[i+2]
        y=.2126*b[i]+.7152*b[i+1]+.0722*b[i+2]
        ma+=x;mb+=y;aa+=x*x;bb+=y*y;ab+=x*y
        delta+=abs(a[i]-b[i])+abs(a[i+1]-b[i+1])+abs(a[i+2]-b[i+2])
    ma/=n;mb/=n;aa=aa/n-ma*ma;bb=bb/n-mb*mb;ab=ab/n-ma*mb
    return {"vulkan_luma":round(ma,2),"d3d12_luma":round(mb,2),
            "d3d12_to_vulkan":round(mb/ma,3) if ma else None,
            "rgb_mae":round(delta/(3*n),3),
            "luma_corr":round(ab/math.sqrt(aa*bb),4) if aa>0 and bb>0 else None}
def main():
    frames=[]
    for p in sorted(CAPTURES.glob("vulkan_*.ppm")):
        other=CAPTURES/p.name.replace("vulkan_","d3d12_",1)
        if not other.exists():continue
        sa,a=read(p);sb,b=read(other)
        if sa!=sb:raise ValueError("Capture dimensions differ")
        frames.append({"name":p.name,**compare(a,b)})
    if len(frames)<20:raise RuntimeError("Missing matched GPU captures")
    DEST.parent.mkdir(parents=True,exist_ok=True)
    DEST.write_text(json.dumps({"matched":len(frames),"note":"No calibrated exposure or tone mapping; not a parity certificate",
                                "frames":frames},indent=2),encoding="utf8")
    for f in frames:
        if any(x in f["name"] for x in ["_0_noon.","_2_sunset.","_20_volume-outside.","_21_volume-boundary.","_22_volume-inside."]):
            print(f)
    print("Compared",len(frames),"frames. Report:",DEST)
if __name__=="__main__":main()

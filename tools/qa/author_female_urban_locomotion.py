#!/usr/bin/env python3
"""NorthStar native 71-joint female idle/walk/run/jump/fall/land authoring.

Forward walk is derived from original backward walking keys. Run, sprint,
jump, fall, land and relaxed idle are NorthStar authored, not original
game motion captures. Jolt remains authoritative for world translation.
"""
from pathlib import Path
import argparse
import hashlib
import json
import math
import os
import shutil
import struct
import sys
import xml.etree.ElementTree as ET
import zlib
from blake3 import blake3

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.import_cp77_humanoid_rigs import decode
from tools.qa.build_native_female_character import pack_listfile,mul
SH=ROOT/"engine/northstarcpp/resources/sharedAssets"
PRE="characters/humanoid/variants/female_urban_01"
V=SH/PRE
A=V/"animations"
RIG=SH/"characters/humanoid/skeletons/female_base.ymt"
PROFILE=SH/"characters/female_urban_01/character.xml"
ST=ROOT.parent/"TMP/FemaleUrbanLocomotion"
STATES=["idle","walk","walk_backward","run","sprint","jump","fall",
        "land_soft","land_medium","land_hard"]
LOOPS={"idle","walk","walk_backward","run","sprint","fall"}
FRAMES={"idle":91,"walk":73,"walk_backward":94,"run":46,
        "sprint":37,"jump":37,"fall":46,
        "land_soft":19,"land_medium":25,"land_hard":31}
FREQ=30.

def qnorm(q):
    s=math.sqrt(sum(a*a for a in q))
    if s<.0001 or not math.isfinite(s):raise ValueError("Bad skeletal quaternion")
    return tuple(a/s for a in q)
def slerp(a,b,t):
    a=qnorm(a);b=qnorm(b)
    dot=sum(x*y for x,y in zip(a,b))
    if dot<0: b=tuple(-x for x in b);dot=-dot
    if dot>.9999:return qnorm(tuple(x*(1-t)+y*t for x,y in zip(a,b)))
    theta=math.acos(max(-1,min(1,dot)));sin=math.sin(theta)
    return qnorm(tuple((math.sin((1-t)*theta)*x+
                    math.sin(t*theta)*y)/sin for x,y in zip(a,b)))
def blend(a,b,t):
    return (tuple(x*(1-t)+y*t for x,y in zip(a[0],b[0])),
        slerp(a[1],b[1],t),
        tuple(x*(1-t)+y*t for x,y in zip(a[2],b[2])))
def rot(k,angle,axis="y"):
    h=angle*.5
    q={"x":(math.sin(h),0.,0.,math.cos(h)),
       "y":(0.,math.sin(h),0.,math.cos(h)),
       "z":(0.,0.,math.sin(h),math.cos(h))}[axis]
    return (k[0],qnorm(mul(k[1],q)),k[2])
def move(k,xyz):
    return (tuple(k[0][i]+xyz[i] for i in range(3)),k[1],k[2])
def rig():
    j=decode(RIG.read_bytes()).findall("./Skeleton/Joint")
    if len(j)!=71:raise ValueError("Native female YMT joint count changed")
    names=[v.get("name") for v in j]
    if len(set(names))!=len(names):raise ValueError("Duplicated skeleton joints")
    rest=[(tuple(float(x.get("t"+a)) for a in "xyz"),
           qnorm(tuple(float(x.get("q"+a)) for a in "xyzw")),
           tuple(float(x.get("s"+a)) for a in "xyz")) for x in j]
    return names,rest
def original():
    f=A/"walk_talk_back.ycd"
    buf=f.read_bytes();n,rawlen=struct.unpack_from("<QQ",buf,16)
    raw=zlib.decompress(buf[-n:],-15)
    if buf[:4]!=b"NEF8" or len(raw)!=rawlen or \
       blake3(raw).digest()!=buf[32:64]:
       raise ValueError("Authentic original walking YCD checksum invalid")
    tracks,frames=struct.unpack_from("<II",raw,64)
    start,bytes_=struct.unpack_from("<QQ",raw,88)
    if tracks!=71 or frames<60 or start+4*tracks+frames*tracks*40>len(raw):
        raise ValueError("Source walking YCD rig mismatch")
    ids=struct.unpack_from("<71I",raw,start)
    if ids!=tuple(range(71)):raise ValueError("Source skeletal track order changed")
    source=[]
    for frame in range(frames):
        keys=[]
        for joint in range(71):
            v=struct.unpack_from("<10f",raw,start+4*tracks+(frame*tracks+joint)*40)
            keys.append((tuple(v[:3]),qnorm(tuple(v[3:7])),tuple(v[7:10])))
        source.append(keys)
    return source,hashlib.sha256(buf).hexdigest()
def sample(source,t):
    x=(t%1)*(len(source)-1)
    i=int(x);j=min(len(source)-1,i+1);alpha=x-i
    return [blend(a,b,alpha) for a,b in zip(source[i],source[j])]
def neutral(names,bind,source):
    # The old authored idle uses the bind pose: wrists around 1.14m.
    # Original walking capture contains relaxed lower hands at 0.94m.
    state=list(bind);idx={n:i for i,n in enumerate(names)}
    full={"LeftArm","RightArm","LeftForeArm","RightForeArm","LeftHand","RightHand"}
    body={"LeftShoulder","RightShoulder","Spine","Spine1","Spine2",
          "Spine3","Neck","Neck1","Head"}
    for name in full|body:
        i=idx[name];state[i]=blend(bind[i],source[0][i],1. if name in full else .60)
    return state
def idle(t,names,base):
    idx={name:i for i,name in enumerate(names)}
    p=list(base);wave=math.sin(2*math.pi*t);aux=math.sin(2*math.pi*t+1.)
    p[idx["Hips"]]=move(p[idx["Hips"]],(0.,.004*wave,0.))
    for name,amplitude in (("Spine1",.014),("Spine2",-.008),
                           ("Spine3",.006),("Neck",.003),("Head",-.005)):
        i=idx[name];p[i]=rot(p[i],amplitude*wave)
    for name,sign in (("LeftArm",1),("RightArm",-1)):
        i=idx[name];p[i]=rot(p[i],sign*.008*aux,"z")
    return p
def walking(t,names,bind,relaxed,source,gait):
    reverse=gait!="walk_backward"
    p=sample(source,(1-t)%1 if reverse else t)
    idx={name:i for i,name in enumerate(names)}
    # No baked world displacement: Jolt motor owns actor translation.
    for name in ("Root","Trajectory","reference_joint"):
        p[idx[name]]=bind[idx[name]]
    i=idx["Hips"];s=p[i]
    p[i]=((bind[i][0][0],s[0][1],bind[i][0][2]),s[1],s[2])
    if gait=="walk_backward":return p
    scale={"walk":1.0,"run":1.30,"sprint":1.46}[gait]
    for name in ("LeftUpLeg","RightUpLeg","LeftLeg","RightLeg",
                 "LeftFoot","RightFoot"):
        i=idx[name];p[i]=blend(relaxed[i],p[i],scale)
    # Remove original conversation gestures, restore natural contra-swing.
    wave=math.sin(2*math.pi*3*t)
    power={"walk":.21,"run":.36,"sprint":.49}[gait]
    for name,sign in (("LeftArm",1),("RightArm",-1)):
        i=idx[name]
        p[i]=rot(blend(relaxed[i],p[i],.2),sign*power*wave)
    for name,sign in (("LeftForeArm",-1),("RightForeArm",1)):
        i=idx[name]
        p[i]=rot(blend(relaxed[i],p[i],.22),sign*.1*wave)
    if gait in ("run","sprint"):
        lean={"run":-.08,"sprint":-.15}[gait]
        for name in ("Spine1","Spine2"):
            i=idx[name];p[i]=rot(p[i],lean*.5)
    return p
def airborne(t,names,base,state):
    p=list(base);idx={n:i for i,n in enumerate(names)}
    if state=="jump":
        squat=math.sin(math.pi*min(1,t/.44)) if t<.44 else 0
        tuck=max(0.,math.sin(math.pi*(t-.36)/.64)) if t>=.36 else 0
        arm=.35+.35*min(1.,t*2.)
    elif state=="fall":
        squat=0.;tuck=.42+.22*math.sin(2*math.pi*t);arm=.68
    else:
        depth={"land_soft":.25,"land_medium":.43,"land_hard":.62}[state]
        peak=math.sin(math.pi*t)
        squat=depth*peak;tuck=.26*peak;arm=.15+.55*peak
    bend=squat+tuck
    for name in ("LeftUpLeg","RightUpLeg"):
        i=idx[name];p[i]=rot(p[i],.55*bend)
    for name in ("LeftLeg","RightLeg"):
        i=idx[name];p[i]=rot(p[i],-.95*bend)
    for name in ("LeftFoot","RightFoot"):
        i=idx[name];p[i]=rot(p[i],.17*bend)
    for name,sign in (("LeftArm",1),("RightArm",-1)):
        i=idx[name];p[i]=rot(p[i],sign*.42*arm)
    for name in ("Spine1","Spine2"):
        i=idx[name];p[i]=rot(p[i],-.07*arm)
    p[idx["Hips"]]=move(p[idx["Hips"]],(0.,-.04*squat,0.))
    return p
def frames_for(state,names,bind,relaxed,source):
    count=FRAMES[state];result=[]
    for frame in range(count):
        t=frame/(count-1)
        if state=="idle":p=idle(t,names,relaxed)
        elif state in ("walk","walk_backward","run","sprint"):
            p=walking(t,names,bind,relaxed,source,state)
        else:p=airborne(t,names,relaxed,state)
        result.append(p)
    if state in LOOPS:result[-1]=result[0]
    return result
def pack(state,frames):
    n=71;data=bytearray(struct.pack("<71I",*range(n)))
    for pose in frames:
        for p,q,s in pose:
            if not all(math.isfinite(v) for v in p+q+s):
                raise ValueError("Nonfinite skeletal key in "+state)
            data.extend(struct.pack("<10f",*(p+qnorm(q)+s)))
    name=(state+"\x00").encode("ascii")
    begin=(112+len(name)+15)&~15
    raw=bytearray(begin)
    struct.pack_into("<IIQQQQ",raw,0,3,1,48,112,0,begin)
    struct.pack_into("<II",raw,64,n,len(frames))
    struct.pack_into("<ff",raw,72,(len(frames)-1)/FREQ,FREQ)
    struct.pack_into("<I",raw,80,int(state in LOOPS))
    struct.pack_into("<QQ",raw,88,begin,len(data))
    raw[112:112+len(name)]=name;raw.extend(data)
    return pack_listfile(11,bytes(raw),PRE+"/animations/"+state+".ycd",
                         "ycd_clip_dictionary")
def amplitude(names,frames,name):
    i=names.index(name);first=frames[0][i][1]
    return max(2*math.acos(min(1,abs(sum(x*y for x,y in zip(first,pose[i][1])))))
               for pose in frames)
def write_meta(names,source_sha):
    cat=ET.Element("AnimationLibrary",{"version":"1","character":"female_urban_01"})
    for state in STATES:
        ET.SubElement(cat,"Animation",{"name":state,
            "source":PRE+"/animations/"+state+".ycd","clip":state})
    for state,entry in (("walk_talk_back","walk_0__talk__neutral_back__01"),
                        ("walk_talk_right","walk_0__talk__neutral_right__01")):
        ET.SubElement(cat,"Animation",{"name":state,
           "source":PRE+"/animations/"+state+".ycd","clip":entry})
    ET.indent(cat,space="  ")
    (ST/"animations.xml").write_bytes(ET.tostring(cat,encoding="utf8",xml_declaration=True))
    tree=ET.parse(PROFILE);states=tree.getroot().find("States")
    roles={"idle":"idle","walking":"walk","running":"run",
           "sprinting":"sprint","jumping":"jump","falling":"fall",
           "landingSoft":"land_soft","landingMedium":"land_medium",
           "landingHard":"land_hard","walk_backward":"walk_backward"}
    for key,value in roles.items():states.set(key,value)
    ET.indent(tree,space="  ")
    tree.write(ST/"character.xml",encoding="utf8",xml_declaration=True)
    report={"schema":"northstar.female-urban-locomotion.v1",
      "native_joint_count":len(names),"states":STATES,
      "source_backward_walk_sha256":source_sha,
      "forward_walk_derived_from_original_backward":True,
      "authored_native_idle_run_sprint_jump_fall_land":True,
      "original_game_run_jump_captures":False,
      "world_root_motion_owner":"Jolt / Endorphin",
      "gpu_visual_accepted":False}
    (ST/"locomotion_audit.json").write_text(
      json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
def atomic_copy(src,dst):
    dst.parent.mkdir(parents=True,exist_ok=True)
    stage=dst.with_name(dst.name+".animation_pending")
    shutil.copy2(src,stage);os.replace(stage,dst)
def install():
    back=ST/"backup_before_locomotion";back.mkdir(parents=True,exist_ok=True)
    targets=[A/"idle.ycd",A/"animations.xml",PROFILE,
             V/"assembly.json",V/"female_urban_01.character.json"]
    for p in targets:
        if p.is_file() and not (back/p.name).exists():
            atomic_copy(p,back/p.name)
    for state in STATES:atomic_copy(ST/(state+".ycd"),A/(state+".ycd"))
    atomic_copy(ST/"animations.xml",A/"animations.xml")
    atomic_copy(ST/"character.xml",PROFILE)
    atomic_copy(ST/"locomotion_audit.json",V/"locomotion_audit.json")
    ass=V/"assembly.json";doc=json.loads(ass.read_text("utf8"))
    doc["availableStates"]=STATES
    doc["airborneClips"]=["jump","fall","land_soft","land_medium","land_hard"]
    doc["fullAnimationGraphVerified"]=False
    ass.write_text(json.dumps(doc,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    file=V/"female_urban_01.character.json"
    doc=json.loads(file.read_text("utf8"))
    doc["animations"]=[{"state":s,"source":PRE+"/animations/"+s+".ycd",
                       "clip":s} for s in STATES]
    doc["authoring"]["animation_source"]="source-derived walk, native authored other states"
    doc["authoring"]["full_locomotion_graph_verified"]=False
    file.write_text(json.dumps(doc,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    if args.apply and (V/"original_motion_audit.json").is_file():
        raise SystemExit("Refusing to replace installed ORIGINAL female motion with procedural clips; use tools/qa/import_original_female_motion.py")
    ST.mkdir(parents=True,exist_ok=True)
    names,bind=rig()
    source,sha=original()
    relaxed=neutral(names,bind,source)
    metrics={}
    for state in STATES:
        keys=frames_for(state,names,bind,relaxed,source)
        (ST/(state+".ycd")).write_bytes(pack(state,keys))
        leg=max(amplitude(names,keys,n) for n in
          ("LeftUpLeg","RightUpLeg","LeftLeg","RightLeg"))
        arms=max(amplitude(names,keys,n) for n in ("LeftArm","RightArm"))
        if state in ("walk","run","sprint","jump","fall") and leg<.12:
            raise RuntimeError("Still/static animation "+state)
        metrics[state]={"frames":len(keys),"duration":round((len(keys)-1)/FREQ,2),
                        "max_leg_motion_rad":round(leg,4),
                        "max_arm_motion_rad":round(arms,4)}
    (ST/"pose_metrics.json").write_text(
        json.dumps(metrics,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    write_meta(names,sha)
    if args.apply:install()
    print(json.dumps({"ok":True,"applied":args.apply,"metrics":metrics},ensure_ascii=False))

if __name__=="__main__":main()

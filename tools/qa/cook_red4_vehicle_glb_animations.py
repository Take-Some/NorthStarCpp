#!/usr/bin/env python3
"""Cook WolvenKit-exported RED4 keyframes to native YMT/YCD at 60 Hz.
Not original-bit-exact; runtime door mesh binding remains separate.
"""
from __future__ import annotations
import argparse,bisect,hashlib,json,math,os,struct,zlib
import xml.etree.ElementTree as ET
from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from blake3 import blake3
from tools.qa.build_native_female_character import read_glb,accessor
PROJECT=ROOT.parent/"Projects/VehicleSystemsTest/assets"
GLBS=ROOT/"out/qa/vehicle_red4_animation_export"
OUT=ROOT/"out/qa/red4_vehicle_animation_cook.json"
VEHICLES={"mt28":("v_mahir_mt28_coach.anims.glb","mahir_mt28"),
          "supron":("v_standard25_mahir_supron.anims.glb","mahir_supron")}
RATE=60.0
def sha(raw):return hashlib.sha256(raw).hexdigest()
def check_finite(v):
    if not all(math.isfinite(x) for x in v):raise ValueError("Nonfinite source pose")
def norm(q):
    check_finite(q)
    n=math.sqrt(sum(x*x for x in q))
    if not .9<n<1.1:raise ValueError("Invalid source quaternion")
    return tuple(x/n for x in q)
def slerp(a,b,t):
    a=norm(a);b=norm(b);dot=sum(x*y for x,y in zip(a,b))
    if dot<0:b=tuple(-x for x in b);dot=-dot
    if dot>.9995:return norm(tuple(x+(y-x)*t for x,y in zip(a,b)))
    theta=math.acos(max(-1,min(1,dot)))
    den=math.sin(theta)
    return tuple((math.sin((1-t)*theta)*x+math.sin(t*theta)*y)/den
               for x,y in zip(a,b))
def sampler_values(doc,blob,spec):
    times=[x[0] for x in accessor(doc,blob,spec["input"])]
    values=accessor(doc,blob,spec["output"])
    if len(times)!=len(values) or not times:
        raise ValueError("Malformed source GLB sampler")
    if any(times[i]>=times[i+1] for i in range(len(times)-1)):
        raise ValueError("Non-monotonic source key timestamps")
    interp=spec.get("interpolation","LINEAR")
    if interp not in ("STEP","LINEAR"):
        raise ValueError("Unsupported source interpolation "+interp)
    return (times,values,interp)
def evaluate(curve,time,path):
    times,values,interp=curve
    if time<=times[0]:return values[0]
    if time>=times[-1]:return values[-1]
    k=bisect.bisect_right(times,time)-1
    if interp=="STEP":return values[k]
    t=(time-times[k])/(times[k+1]-times[k])
    if path=="rotation":return slerp(values[k],values[k+1],t)
    return tuple(a+(b-a)*t for a,b in zip(values[k],values[k+1]))
def nef8(raw,meta,kind):
    compressed=zlib.compress(raw,9,wbits=-15)
    header=bytearray(64)
    struct.pack_into("<4sBBHHHIQQ",header,0,b"NEF8",2,6,kind,7,2,1,
                     len(compressed),len(raw))
    header[32:64]=blake3(raw).digest()
    result=bytes(header)+json.dumps(meta,separators=(",",":")).encode()+compressed
    if zlib.decompress(result[-len(compressed):],-15)!=raw:
        raise ValueError("Native asset compression roundtrip failed")
    return result
def clip_data(doc,blob,anim,names,joints,source,slug,skeleton_ref):
    name=anim.get("name")
    sourceclips=source["originalAnimationLibrary"]["clips"]
    if name not in sourceclips:raise ValueError("Unknown RED4 clip: "+str(name))
    duration=sourceclips[name]["durationSeconds"]
    if not .1<=duration<=60:raise ValueError("Invalid original clip duration")
    frames=round(duration*RATE)+1
    if not 2<=frames<=3601:raise ValueError("Unexpected animation sampling range")
    tracks={}
    for channel in anim["channels"]:
        target=channel["target"]
        node=target["node"]
        path=target["path"]
        if node not in joints or path not in ("translation","rotation","scale"):
            raise ValueError("Animation targets nonrig node or unsupported property")
        key=(node,path)
        if key in tracks:raise ValueError("Duplicate source GLB animation channel")
        track=sampler_values(doc,blob,anim["samplers"][channel["sampler"]])
        if track[0][0]<-.01 or track[0][-1]>duration+.01:
            raise ValueError("Original animation key lies outside source duration")
        tracks[key]=track
    if not tracks:raise ValueError("Original animation contains no keyed joints")
    samples=[]
    varying=[]
    for joint in joints:
        node=doc["nodes"][joint]
        p0=node.get("translation",[0,0,0])
        q0=node.get("rotation",[0,0,0,1])
        s0=node.get("scale",[1,1,1])
        joint_samples=[]
        for frame in range(frames):
            t=duration*frame/(frames-1)
            p=(evaluate(tracks[(joint,"translation")],t,"translation")
               if (joint,"translation") in tracks else p0)
            q=(evaluate(tracks[(joint,"rotation")],t,"rotation")
               if (joint,"rotation") in tracks else q0)
            s=(evaluate(tracks[(joint,"scale")],t,"scale")
               if (joint,"scale") in tracks else s0)
            pose=tuple(p)+norm(q)+tuple(s)
            if len(pose)!=10 or min(pose[7:])<=0:raise ValueError("Invalid source TRS sample")
            check_finite(pose)
            joint_samples.append(pose)
        if any(max(abs(a-b) for a,b in zip(joint_samples[0],sample))>1e-5
               for sample in joint_samples[1:]):
            varying.append(node["name"])
        samples.append(joint_samples)
    if not varying:raise ValueError("Source clip has no dynamic joints")
    count=len(joints)
    payload=bytearray(struct.pack("<"+"I"*count,*range(count)))
    for frame in range(frames):
        for values in samples:
            payload.extend(struct.pack("<10f",*values[frame]))
    if len(payload)!=count*(4+40*frames):
        raise ValueError("Invalid native YCD payload length")
    clipname=name.encode("ascii")+b"\x00"
    str_off=112
    payload_off=(str_off+len(clipname)+15)&~15
    body=bytearray(payload_off)
    struct.pack_into("<IIQQQQ",body,0,3,1,48,str_off,0,payload_off)
    body[str_off:str_off+len(clipname)]=clipname
    struct.pack_into("<II",body,64,count,frames)
    struct.pack_into("<ff",body,72,(frames-1)/RATE,RATE)
    struct.pack_into("<I",body,80,0)
    struct.pack_into("<QQ",body,88,len(body),len(payload))
    body.extend(payload)
    logical=f"animations/vehicles/{slug}/{name}.ycd"
    meta={"schema":"newengine.asset.list_file.header_metadata",
          "logical_path":logical,"content_kind":"ycd_clip_dictionary",
          "source_format":"Cyberpunk2077.RED4.animAnimSet/WolvenKit.GLTF",
          "source_anims_sha256":source["originalAnimationLibrary"]["sourceSHA256"],
          "original_rig_sha256":source["originalRigSHA256"],
          "source_glb_sha256":source["_glb_sha256"],
          "resampling_rate_hz":RATE,"resampled_from_original_keys":True,
          "original_duration_seconds":duration,
          "original_curves_bit_exact":False,
          "runtime_door_visual_skinning_verified":False,
          "entries":[{"name":name,"dependencies":[{
              "kind":"skeleton","reference":skeleton_ref}]}]}
    data=nef8(bytes(body),meta,11)
    info={"asset":logical,"sha256":sha(data),
          "durationSeconds":duration,"frameCount":frames,"jointTracks":count,
          "animatedJointNames":varying}
    return data,info
def skeleton_data(doc,body,source,slug):
    skin=doc["skins"][0]
    nodes=doc["nodes"]
    joints=skin["joints"]
    original=source["bones"]
    names=[nodes[i].get("name") for i in joints]
    if names!=[b["name"] for b in original]:
        raise ValueError("WolvenKit GLB bone order differs from original RED4 rig")
    if len(joints)!=len(set(joints)):raise ValueError("Duplicate GLB skin joint")
    parents={child:i for i,n in enumerate(nodes)
             for child in n.get("children",[])}
    root=ET.Element("Metadata")
    sk=ET.SubElement(root,"Skeleton",source_format="northstar.red4.gltf-rig.v1")
    attrs=("tx","ty","tz","qx","qy","qz","qw","sx","sy","sz")
    for index,(node_id,bone) in enumerate(zip(joints,original)):
        parent=bone["parentIndex"]
        if parents.get(node_id)!=(joints[parent] if parent>=0 else 0):
            raise ValueError("Original RED4 skeleton parent mismatch")
        node=nodes[node_id]
        pos=node.get("translation",[0,0,0])
        quat=norm(node.get("rotation",[0,0,0,1]))
        scale=node.get("scale",[1,1,1])
        if len(pos)!=3 or len(scale)!=3:raise ValueError("Invalid source GLB node pose")
        check_finite(pos+scale)
        if min(scale)<=0:raise ValueError("Nonpositive RED4 rest-pose scale")
        values=pos+list(quat)+scale
        item={"index":str(index),"tag":str(index),"name":bone["name"],
              "parent_index":str(parent)}
        if parent>=0:item["parent"]=original[parent]["name"]
        item.update({k:format(v,".9f") for k,v in zip(attrs,values)})
        ET.SubElement(sk,"Joint",item)
    ET.SubElement(sk,"Anchors",eye_height="0")
    raw=ET.tostring(root,encoding="utf8",xml_declaration=True)
    name=f"models/{slug}/red4_deformation.ymt"
    meta={"schema":"newengine.asset.list_file.header_metadata",
      "logical_path":name,"content_kind":"ymt_skeleton",
      "source_format":"Cyberpunk2077-WolvenKit-GLB",
      "original_red4_rig_sha256":source["originalRigSHA256"],"entries":[]}
    cooked=nef8(raw,meta,10)
    return name,cooked,names,joints
def run(apply):
    staged=[]
    details={}
    for kind,(filename,slug) in VEHICLES.items():
        source_path=PROJECT/"vehicles"/(slug+".red4-rig.json")
        source=json.loads(source_path.read_text("utf8"))
        if source.get("vehicle")!=kind:raise ValueError("Vehicle source mismatch")
        glb=GLBS/filename
        source["_glb_sha256"]=sha(glb.read_bytes())
        doc,blob=read_glb(glb)
        if len(doc.get("animations",[]))!=source["originalAnimationLibrary"]["clipCount"]:
            raise ValueError("GLB clip count changed since RED4 extraction")
        ref,ydata,names,joints=skeleton_data(doc,blob,source,slug)
        staged.append((PROJECT/ref,ydata))
        clips=[]
        for animation in doc["animations"]:
            data,record=clip_data(doc,blob,animation,names,joints,source,slug,ref)
            staged.append((PROJECT/record["asset"],data))
            clips.append(record)
        details[kind]={"originalGLB":str(glb),
          "originalGLBSHA256":source["_glb_sha256"],
          "skeleton":ref,"skeletonSHA256":sha(ydata),
          "jointCount":len(joints),"clips":clips,
          "runtimeVehicleDoorPoseConsumerVerified":False}
    for target,data in staged:
        if target.is_file() and target.read_bytes()!=data:
            raise ValueError("Refusing to overwrite customized animation: "+str(target))
    if apply:
        for target,data in staged:
            target.parent.mkdir(parents=True,exist_ok=True)
            if not target.is_file():
                temporary=target.with_suffix(target.suffix+".pending")
                if temporary.exists():raise FileExistsError(temporary)
                try:
                    temporary.write_bytes(data)
                    if temporary.read_bytes()!=data:raise IOError("Incomplete animation write")
                    os.replace(temporary,target)
                finally:temporary.unlink(missing_ok=True)
    report={"schema":"northstar.vehicle.red4-gltf-to-ycd.v1",
      "originalArchiveModified":False,"applied":apply,
      "nativeAssets":len(staged),"originalBitsExactlyPreserved":False,
      "runtimeDoorSkinningVerified":False,
      "sourceInterpolationResampling":"60Hz-LINEAR-STEP-SLERP",
      "vehicles":details}
    OUT.parent.mkdir(parents=True,exist_ok=True)
    OUT.write_text(json.dumps(report,indent=2)+"\n","utf8")
    print(json.dumps({k:{"bones":v["jointCount"],"clips":len(v["clips"]),
      "dynamicTracks":[len(x["animatedJointNames"]) for x in v["clips"]]}
      for k,v in details.items()},indent=2))
    return report
if __name__=="__main__":
    args=argparse.ArgumentParser()
    args.add_argument("--apply",action="store_true")
    run(args.parse_args().apply)

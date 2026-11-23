#!/usr/bin/env python3
"""Convert authentic Unreal AnimSequence FBX clips into NorthStar YMT and YCD.

The source material is UnrealEditor-exported FBX (transcoded to glTF 2.0).
Bones, hierarchy, and animation curves are retained; 30Hz key resampling
is explicit, never procedural motion. Native YMT rig identity is tied to
original bone names, parents and identical local rest transforms.
This does NOT create skinned mesh vertices or prove runtime skinning.
"""
from __future__ import annotations
from collections import defaultdict,Counter
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import sys
import xml.etree.ElementTree as ET
import zlib

from blake3 import blake3
ROOT=Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:sys.path.insert(0,str(ROOT))
PROJECT=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
MIGRATION=PROJECT/"migration"
SOURCE=MIGRATION/"exports"/"gltf"/"AnimSequence"
FBX=MIGRATION/"exports"/"geometry"/"AnimSequence"
RIGS=PROJECT/"assets"/"characters"/"unreal"/"rigs"
CLIPS=PROJECT/"assets"/"animations"/"unreal"
REPORT=MIGRATION/"native_animation_conversion.json"
from tools.dev.cp77_glb_to_ydr import glb_data
from tools.qa.convert_cp77_original_glb_animations import accessor,interp
from tools.qa.import_cp77_humanoid_rigs import decode as verify_ymt
from tools.dev.convert_native_animation_ycd import verify_ycd

FPS=30.
MAX_FRAMES=12000
MAX_BONES=2048

def write_once(path:Path,content:bytes):
    path.parent.mkdir(parents=True,exist_ok=True)
    if path.exists():
        if path.read_bytes()!=content:
            raise FileExistsError("Existing native animation/rig was modified: "+str(path))
        return "unchanged"
    with path.open("xb") as file:file.write(content)
    return "created"

def rig_info(data):
    nodes=data.get("nodes",[])
    parent={}
    for i,node in enumerate(nodes):
        for child in node.get("children",[]):
            if child in parent:raise ValueError("Bone node with multiple parents")
            parent[child]=i
    bones=[i for i,node in enumerate(nodes) if node.get("name")!="RootNode"]
    if not 1<=len(bones)<=MAX_BONES:raise ValueError("Invalid bone count")
    index={old:i for i,old in enumerate(bones)}
    names=[]
    records=[]
    for old in bones:
        node=nodes[old]
        name=node.get("name")
        if not isinstance(name,str) or not re.fullmatch("[A-Za-z0-9_.:-]{1,100}",name):
            raise ValueError("Malformed/unknown UE joint name")
        if name in names:raise ValueError("Duplicate bone in UE animation")
        names.append(name)
        original_parent=parent.get(old,-1)
        skeleton_parent=index.get(original_parent,-1)
        if skeleton_parent>=index[old]:
            raise ValueError("Non-topological hierarchy in FBX export")
        t=tuple(map(float,node.get("translation",[0.,0.,0.])))
        q=tuple(map(float,node.get("rotation",[0.,0.,0.,1.])))
        s=tuple(map(float,node.get("scale",[1.,1.,1.])))
        qlen=math.sqrt(sum(x*x for x in q))
        if (not .95<qlen<1.05 or not all(math.isfinite(x) for x in t+q+s)
                or any(v<=0 for v in s)):
            raise ValueError("Invalid Unreal local bind pose")
        q=tuple(v/qlen for v in q)
        records.append((name,skeleton_parent,t,q,s))
    key=[(name,parent) for name,parent,*_ in records]
    fingerprint=hashlib.sha256(json.dumps(key).encode("utf-8")).hexdigest()[:12]
    return fingerprint,records,index

def slug_for(relative:Path):
    folders=relative.parts
    if "Enemy_Gruntling_Guardian" in folders:return "gruntling_guardian"
    if "Enemy_Great_Spider" in folders:return "greater_spider"
    if "Characters" in folders:return "player_mannequin"
    raise ValueError("Unknown original Unreal skeletal resource category: "+str(relative))

def envelope(kind,body,logical,content_kind,dependencies=None):
    compressor=zlib.compressobj(9,wbits=-15)
    zipped=compressor.compress(body)+compressor.flush()
    header=bytearray(64)
    struct.pack_into("<4sBBHHHIQQ",header,0,b"NEF8",2,6,kind,7,2,1,
                     len(zipped),len(body))
    header[32:64]=blake3(body).digest()
    meta={"schema":"newengine.asset.list_file.header_metadata",
          "logical_path":logical,
          "content_kind":content_kind,
          "source_format":"unreal.original.fbx.gltf2",
          "entries":([] if dependencies is None else [{
              "name":Path(logical).stem,
              "dependencies":[{"kind":"skeleton","reference":dependencies}]}])}
    return bytes(header)+json.dumps(meta,separators=(",",":"),
                                    ensure_ascii=False).encode("utf-8")+zipped

def skeleton_ymlike(records,logical):
    root=ET.Element("Metadata")
    skeleton=ET.SubElement(root,"Skeleton",
                           source_format="northstar.unreal.glb_joint_hierarchy.v1")
    names=[r[0] for r in records]
    for i,(name,parent,t,q,s) in enumerate(records):
        attrs={"index":str(i),"tag":str(i),"name":name,
               "parent_index":str(parent)}
        if parent>=0:attrs["parent"]=names[parent]
        fields=("tx","ty","tz","qx","qy","qz","qw","sx","sy","sz")
        values=(*t,*q,*s)
        attrs.update({key:format(value,".9g") for key,value in zip(fields,values)})
        ET.SubElement(skeleton,"Joint",attrs)
    ET.SubElement(skeleton,"Anchors",eye_height="0")
    body=ET.tostring(root,encoding="utf-8",xml_declaration=True)
    return envelope(10,body,logical,"ymt_skeleton")

def create_clip(glb:Path,relative:Path,document:dict,binary:bytes,
                records,index,logical,rig_path):
    animations=document.get("animations",[])
    if len(animations)!=1:raise ValueError("Original FBX has not exactly one animation take")
    channels=animations[0].get("channels",[])
    samples=animations[0].get("samplers",[])
    tracks={}
    end=0.
    source_keys=0
    for channel in channels:
        target=channel.get("target",{})
        node=target.get("node")
        kind=target.get("path")
        if node not in index:
            if document["nodes"][node].get("name")=="RootNode":
                raise ValueError("Animated dummy node would lose original motion")
            raise ValueError("Animation channel points to non-rig node")
        if kind not in ("translation","rotation","scale"):
            raise ValueError("Unsupported original animation channel "+str(kind))
        sampler=samples[channel["sampler"]]
        interpolation=sampler.get("interpolation","LINEAR")
        if interpolation not in ("LINEAR","STEP"):
            raise ValueError("Unsupported interpolation: "+interpolation)
        times=[x[0] for x in accessor(document,binary,sampler["input"])]
        values=accessor(document,binary,sampler["output"])
        if not times or len(times)!=len(values) or any(not math.isfinite(x) for x in times):
            raise ValueError("Invalid original Unreal sampled curve")
        if any(b<=a for a,b in zip(times,times[1:])):
            raise ValueError("Non-monotonic original Unreal curve time")
        if any(not math.isfinite(v) for row in values for v in row):
            raise ValueError("Nonfinite source motion key")
        idx=index[node]
        if (idx,kind) in tracks:raise ValueError("Duplicate original bone curve")
        tracks[(idx,kind)]=(times,values,interpolation)
        end=max(end,times[-1])
        source_keys+=len(times)
    frames=int(round(end*FPS))+1
    if not 2<=frames<=MAX_FRAMES or not 0.01<=end<=500:
        raise ValueError("Source animation duration unsupported")
    name=relative.stem
    if not re.fullmatch("[A-Za-z0-9_.-]{1,128}",name):
        raise ValueError("Unsafe original Unreal clip name")
    n=len(records)
    out=bytearray(struct.pack("<"+str(n)+"I",*range(n)))
    for frame in range(frames):
        t=min(frame/FPS,end)
        for i,(_,_,p,q,s) in enumerate(records):
            vals=[]
            for typ,default in (("translation",p),("rotation",q),("scale",s)):
                tr=tracks.get((i,typ))
                vals.extend(interp(tr[0],tr[1],t,tr[2]) if tr else default)
            if not all(math.isfinite(v) for v in vals):
                raise ValueError("Invalid resampled original Unreal pose")
            out.extend(struct.pack("<10f",*vals))
    string=name.encode("ascii")+b"\x00"
    offset=(112+len(string)+15)&~15
    body=bytearray(offset)
    struct.pack_into("<IIQQQQ",body,0,3,1,48,112,0,offset)
    body[112:112+len(string)]=string
    struct.pack_into("<II",body,48+16,n,frames)
    struct.pack_into("<ff",body,48+24,(frames-1)/FPS,FPS)
    struct.pack_into("<I",body,48+32,0)
    struct.pack_into("<QQ",body,48+40,offset,len(out))
    body.extend(out)
    native=envelope(11,bytes(body),logical,"ycd_clip_dictionary",rig_path)
    return native,{"original_fbx":str((FBX/relative.with_suffix(".fbx")).relative_to(MIGRATION).as_posix()),
                   "original_fbx_sha256":hashlib.sha256((FBX/relative.with_suffix(".fbx")).read_bytes()).hexdigest(),
                   "source_export_glb":str(glb.relative_to(MIGRATION).as_posix()),
                   "source_export_glb_sha256":hashlib.sha256(glb.read_bytes()).hexdigest(),
                   "bone_count":n,"frames":frames,"fps":FPS,"duration_seconds":end,
                   "source_keys":source_keys,"original_interpolation":"LINEAR/STEP",
                   "resampled":True,"original_mesh_skinning_verified":False}

def run():
    files=sorted(SOURCE.rglob("*.glb"))
    data=[]
    groups=defaultdict(list)
    for file in files:
        doc,blob=glb_data(file)
        signature,records,index=rig_info(doc)
        relative=file.relative_to(SOURCE)
        group=slug_for(relative)
        groups[(group,signature)].append((file,doc,blob,relative,records,index))
    expected={"player_mannequin":43,"gruntling_guardian":23,"greater_spider":26}
    if len(groups)!=3:raise ValueError("Expected three unique original ActionRPG rig groups")
    report={"schema":"northstar.actionrpg.native_animations.v1",
            "source_animations":len(files),"rigs":[],"clips":[],"errors":[]}
    for (group,signature),assets in sorted(groups.items()):
        baseline=assets[0][4]
        if len(baseline)!=expected[group]:
            raise ValueError("Unexpected source rig bone count: "+group)
        for _,_,_,_,records,_ in assets:
            if len(records)!=len(baseline):
                raise ValueError("Source clip rig length mismatch")
            for a,b in zip(baseline,records):
                if a[:2]!=b[:2]:
                    raise ValueError("Original source rig name-parent mismatch")
                for index in (2,3,4):
                    if max(abs(x-y) for x,y in zip(a[index],b[index]))>1e-5:
                        raise ValueError("Original UE source rest-pose differs; refusing retarget")
        rig_path="characters/unreal/rigs/"+group+".ymt"
        rig_file=PROJECT/"assets"/rig_path
        rig=skeleton_ymlike(baseline,rig_path)
        write_once(rig_file,rig)
        verified=verify_ymt(rig)
        joints=verified.findall("./Skeleton/Joint")
        if len(joints)!=len(baseline):
            raise ValueError("NorthStar YMT joint verification failed")
        report["rigs"].append({"name":group,"fingerprint":signature,
                               "native_path":rig_path,
                               "sha256":hashlib.sha256(rig).hexdigest(),
                               "joints":len(joints),"source_clips":len(assets),
                               "source_is_original_fbx":True})
        for glb,doc,blob,relative,records,index in assets:
            logical="animations/unreal/"+relative.with_suffix(".ycd").as_posix()
            target=PROJECT/"assets"/logical
            try:
                native,metadata=create_clip(glb,relative,doc,blob,records,index,
                                            logical,rig_path)
                write_once(target,native)
                verified=verify_ycd(native,relative.stem)
                if verified["tracks"]!=len(records):
                    raise ValueError("Native YCD bone track verification failed")
                metadata.update({"native_path":logical,"native_sha256":verified["sha256"],
                                 "rig":rig_path,"status":"cooked_ycd"})
                report["clips"].append(metadata)
            except Exception as exc:
                report["errors"].append({"source":relative.as_posix(),"error":str(exc)[:600]})
        REPORT.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return {
        "source_glb":len(files),
        "rigs":len(report["rigs"]),
        "native_ycd":len(report["clips"]),
        "native_bones":[(r["name"],r["joints"]) for r in report["rigs"]],
        "errors":report["errors"][:20],
        "report":str(REPORT),
        "status":"source animation and rig import only; skinned mesh not yet available"
    }

if __name__=="__main__":
    print(json.dumps(run(),ensure_ascii=False,indent=2))

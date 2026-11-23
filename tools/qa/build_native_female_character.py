#!/usr/bin/env python3
"""Author a reusable NorthStar female character from a locally imported skinned mesh.

The 77-influence source armature is mapped to the validated 71-joint NorthStar
humanoid rig. Source mesh positions/UVs/triangles are retained. 16 helper joints
are explicitly collapsed to their anatomical parents; no skinning parity claim.
The visual PBR textures are NorthStar-authored, NOT original-source textures.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import pathlib
import shutil
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET
import zlib
from blake3 import blake3

ROOT=pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.import_cp77_humanoid_rigs import decode
from tools.qa.install_native_humanoid_skeletons import native_ymt

SOURCE=ROOT.parent/"Projects/KaylaNightCity/migration/source-assets/models/characters/cyberpunk/cp_civilian_woman_a/cp_civilian_woman_a.glb"
BENCH=ROOT.parent/"Projects/CyberpunkRendererBenchmark/assets/animations/cp77/woman_base"
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
BASE=SHARED/"characters/humanoid/variants/female_urban_01"
RIG=SHARED/"characters/humanoid/skeletons/female_base.ymt"
TOOLS=ROOT.parent/"Tools"
PREFIX="characters/humanoid/variants/female_urban_01"
IDENTITY=(1.,0.,0.,0., 0.,1.,0.,0., 0.,0.,1.,0., 0.,0.,0.,1.)

def read_glb(path: pathlib.Path):
    data=path.read_bytes()
    if len(data)<24 or data[:4]!=b"glTF" or struct.unpack_from("<I",data,8)[0]!=len(data):
        raise ValueError("Invalid GLB container")
    i=12
    doc=blob=None
    while i<len(data):
        n,kind=struct.unpack_from("<I4s",data,i);i+=8
        if n<0 or i+n>len(data):raise ValueError("Invalid GLB chunk")
        if kind==b"JSON":doc=json.loads(data[i:i+n])
        elif kind==b"BIN\x00":blob=data[i:i+n]
        i+=n
    if doc is None or blob is None or len(doc.get("skins",[]))!=1:
        raise ValueError("Expected one source GLB armature and binary data")
    return doc,blob

def accessor(doc,blob,idx):
    a=doc["accessors"][idx]
    types={"SCALAR":1,"VEC2":2,"VEC3":3,"VEC4":4,"MAT4":16}
    widths={5121:(1,"B"),5123:(2,"H"),5125:(4,"I"),5126:(4,"f")}
    if a.get("sparse") or a["type"] not in types or a["componentType"] not in widths:
        raise ValueError("Unsupported GLB attribute accessor")
    width=types[a["type"]];byte,fmt=widths[a["componentType"]]
    view=doc["bufferViews"][a["bufferView"]]
    offset=view.get("byteOffset",0)+a.get("byteOffset",0)
    stride=view.get("byteStride",width*byte)
    count=a["count"]
    if count<1 or count>500000 or stride<width*byte or offset+(count-1)*stride+width*byte>len(blob):
        raise ValueError("Unsafe GLB attribute range")
    unpack=struct.Struct("<"+str(width)+fmt)
    return [unpack.unpack_from(blob,offset+i*stride) for i in range(count)]

def mul(a,b):
    x,y,z,w=a;u,v,t,s=b
    return (w*u+x*s+y*t-z*v,w*v-x*t+y*s+z*u,w*t+x*v-y*u+z*s,w*s-x*u-y*v-z*t)
def rotate(q,v):
    a=mul(mul(q,(v[0],v[1],v[2],0.)),(-q[0],-q[1],-q[2],q[3]))
    return a[:3]

HELPERS={
    "l_SHL_0_JNT":"LeftArm","l_SHL_1_JNT":"LeftArm",
    "r_SHL_0_JNT":"RightArm","r_SHL_1_JNT":"RightArm",
    "l_Wrist_0_JNT":"LeftForeArm","l_Wrist_1_JNT":"LeftForeArm","l_Wrist_2_JNT":"LeftForeArm",
    "r_Wrist_0_JNT":"RightForeArm","r_Wrist_1_JNT":"RightForeArm","r_Wrist_2_JNT":"RightForeArm",
    "l_calf_0_JNT":"LeftLeg","r_calf_0_JNT":"RightLeg",
    "l_thigh_0_JNT":"LeftUpLeg","l_thigh_1_JNT":"LeftUpLeg",
    "r_thigh_0_JNT":"RightUpLeg","r_thigh_1_JNT":"RightUpLeg",
}
ROLES=["skin","skin","jacket","jacket","pants","pants","pants","boots","jacket","jacket","skin"]
PARAMS={
  "skin":("212,163,143",.82,0),
  "jacket":("46,61,72",.78,.04),
  "pants":("56,64,73",.91,0),
  "boots":("32,36,41",.67,.06),
}

def validate_rig(doc,xml):
    joints=xml.findall("./Skeleton/Joint")
    names={joint.get("name"):i for i,joint in enumerate(joints)}
    if len(joints)!=71:raise ValueError("Expected 71-joint native female skeleton")
    world=[]
    for joint in joints:
        a=joint.attrib
        pos=tuple(float(a["t"+k]) for k in "xyz")
        quat=tuple(float(a["q"+k]) for k in "xyzw")
        parent=int(a["parent_index"])
        if parent>=0:
            p,q=world[parent]
            rotated=rotate(q,pos)
            pos=tuple(p[k]+rotated[k] for k in range(3))
            quat=mul(q,quat)
        world.append((pos,quat))
    src_names=[doc["nodes"][j].get("name") for j in doc["skins"][0]["joints"]]
    if len(src_names)!=77 or len(set(src_names))!=77:
        raise ValueError("Unexpected GLB female armature")
    if set(src_names)-set(names)!=set(HELPERS):
        raise ValueError("Unverified source helper joints")
    mapped=[names.get(name,names.get(HELPERS.get(name,""),-1)) for name in src_names]
    if any(i<0 for i in mapped):raise ValueError("Unmapped armature joint")
    mismatches=[]
    for idx,src in enumerate(src_names):
        if src not in names:continue
        point=doc["nodes"][doc["skins"][0]["joints"][idx]].get("translation")
        if point is None:raise ValueError("Source bone has no bind translation")
        mismatches.append(math.dist(point,world[names[src]][0]))
    if len(mismatches)!=61 or max(mismatches)>.002:
        raise ValueError("Source/target bind positions disagree")
    return mapped,max(mismatches)

def pack_listfile(kind,body,logical,content_type):
    compressor=zlib.compressobj(9,wbits=-15)
    packed=compressor.compress(body)+compressor.flush()
    h=bytearray(64)
    struct.pack_into("<4sBBHHHIQQ",h,0,b"NEF8",2,6,kind,7,2,1,len(packed),len(body))
    h[32:64]=blake3(body).digest()
    meta={"schema":"newengine.asset.list_file.header_metadata",
          "logical_path":logical,"content_kind":content_type,
          "authored_by":"NorthStar Asset Cooking Pipeline","entries":[]}
    return bytes(h)+json.dumps(meta,separators=(",",":")).encode()+packed

def build_model(doc,blob,remap):
    strings=bytearray()
    def add_string(s):
        offset=len(strings)
        strings.extend(s.encode("utf-8")+b"\x00")
        return offset
    nameoffset=add_string("female_urban_01")
    parts=[]
    total_vertices=total_indices=0
    allpositions=[]
    changed=vertices_with_helpers=0
    for mesh_id,mesh in enumerate(doc["meshes"]):
        if len(mesh.get("primitives",[]))!=1:raise ValueError("Expected one primitive per mesh part")
        item=mesh["primitives"][0]
        attributes=item["attributes"]
        pos=accessor(doc,blob,attributes["POSITION"])
        nor=accessor(doc,blob,attributes["NORMAL"])
        uv=accessor(doc,blob,attributes["TEXCOORD_0"])
        joints=accessor(doc,blob,attributes["JOINTS_0"])
        weights=accessor(doc,blob,attributes["WEIGHTS_0"])
        idx=accessor(doc,blob,item["indices"])
        if any(len(x)!=len(pos) for x in [nor,uv,joints,weights]):
            raise ValueError("GLB vertex stream counts do not agree")
        indices=[x[0] for x in idx]
        if len(indices)%3 or max(indices)>=len(pos):raise ValueError("Invalid triangle indices")
        nameoff=add_string("section_"+str(mesh_id).zfill(2))
        materialoff=add_string(f"{PREFIX}/materials/urban.ymat@{ROLES[mesh_id]}")
        vertices=bytearray()
        skin_stream=bytearray()
        for xyz,n,uv0,js,ws in zip(pos,nor,uv,joints,weights):
            if not all(math.isfinite(v) for v in xyz+n+uv0+ws):
                raise ValueError("Nonfinite mesh data")
            influences={}
            has_helper=False
            for source_joint,w in zip(js,ws):
                if w<0 or w>1 or source_joint>=len(remap):
                    raise ValueError("Invalid source skin influence")
                if w>0:
                    if remap[source_joint]<0 or remap[source_joint]>=71:
                        raise ValueError("Out of bounds native bone index")
                    if source_joint!=remap[source_joint]: # different ordering even for identical names
                        changed+=1
                    if doc["nodes"][doc["skins"][0]["joints"][source_joint]].get("name") in HELPERS:
                        has_helper=True
                    target=remap[source_joint]
                    influences[target]=influences.get(target,0.)+w
            if has_helper:vertices_with_helpers+=1
            total=sum(influences.values())
            if not .98<=total<=1.02:raise ValueError("Unnormalized source skin")
            sorted_influences=sorted(influences.items(),key=lambda pair:-pair[1])[:8]
            ids=[x for x,_ in sorted_influences]+[0]*(8-len(sorted_influences))
            vals=[v/total for _,v in sorted_influences]+[0.]*(8-len(sorted_influences))
            vertices.extend(struct.pack("<8f",*xyz,*n,*uv0))
            for start in (0,4):
                skin_stream.extend(struct.pack("<4H",*ids[start:start+4]))
                skin_stream.extend(struct.pack("<4f",*vals[start:start+4]))
        lo=tuple(min(v[i] for v in pos) for i in range(3))
        hi=tuple(max(v[i] for v in pos) for i in range(3))
        part=struct.pack("<4I6f2I",nameoff,materialoff,len(pos),len(indices),*(lo+hi),1,48)
        # Engine ABI: contiguous 32-byte geometry array, then contiguous
        # 48-byte skin palette array, then triangle indices. NOT interleaved.
        if len(vertices)!=len(pos)*32 or len(skin_stream)!=len(pos)*48:
            raise ValueError("Invalid planar YDD v4 vertex streams")
        part+=vertices+skin_stream+struct.pack("<"+str(len(indices))+"I",*indices)
        parts.append(part)
        allpositions.extend(pos)
        total_vertices+=len(pos);total_indices+=len(indices)
    if len(parts)!=11:raise ValueError("Unexpected model body section count")
    # The original full-body GLB omits facial geometry. Import a compatible
    # source-backed head from the separately extracted female crowd skinned
    # mesh, rather than silently shipping a headless player avatar.
    head_source=SOURCE.parents[1]/"crowd/crowd__districts_wa_casual_01.glb"
    head_doc,head_blob=read_glb(head_source)
    if len(head_doc.get("skins",[]))!=1 or len(head_doc.get("meshes",[]))!=2:
        raise ValueError("Unexpected female crowd head source")
    head_skin=head_doc["skins"][0]
    native_names={j.get("name"):i for i,j in
        enumerate(decode(RIG.read_bytes()).findall("./Skeleton/Joint"))}
    head_names=[head_doc["nodes"][i]["name"] for i in head_skin["joints"]]
    if len(head_names)!=18 or any(name not in native_names for name in head_names):
        raise ValueError("Female crowd head rig incompatible")
    if {"Head","Neck","Neck1"}-set(head_names):
        raise ValueError("Head/neck skin joints are absent")
    head_mesh=head_doc["meshes"][1]
    if len(head_mesh.get("primitives",[]))!=1:
        raise ValueError("Expected one female head mesh primitive")
    head_pr=head_mesh["primitives"][0]
    attr=head_pr["attributes"]
    head_pos=accessor(head_doc,head_blob,attr["POSITION"])
    head_normals=accessor(head_doc,head_blob,attr["NORMAL"])
    head_uv=accessor(head_doc,head_blob,attr["TEXCOORD_0"])
    head_joints=accessor(head_doc,head_blob,attr["JOINTS_0"])
    head_weights=accessor(head_doc,head_blob,attr["WEIGHTS_0"])
    head_idx=[v[0] for v in accessor(head_doc,head_blob,head_pr["indices"])]
    if (len(head_pos)!=392 or len(head_idx)!=1146 or
        any(len(v)!=len(head_pos) for v in
            (head_normals,head_uv,head_joints,head_weights)) or
        max(head_idx)>=len(head_pos) or min(p[1] for p in head_pos)<1.50 or
        max(p[1] for p in head_pos)>1.95):
        raise ValueError("Unexpected or unsafe extracted female head geometry")
    geometry=bytearray()
    skin_bytes=bytearray()
    for xyz,nor,uv0,ids,vals in zip(
        head_pos,head_normals,head_uv,head_joints,head_weights):
        if not all(math.isfinite(v) for v in xyz+nor+uv0+vals):
            raise ValueError("Non-finite female head geometry")
        weights={}
        for joint,weight in zip(ids,vals):
            if joint<0 or joint>=len(head_names) or weight<0 or weight>1:
                raise ValueError("Invalid source head palette")
            target=native_names[head_names[joint]]
            weights[target]=weights.get(target,0.)+weight
        total=sum(weights.values())
        if not .98<=total<=1.02:
            raise ValueError("Head skin weights are not normalized")
        ordered=sorted(weights.items(),key=lambda item:-item[1])[:8]
        mapped_ids=[idx for idx,_ in ordered]+[0]*(8-len(ordered))
        mapped_ws=[w/total for _,w in ordered]+[0.]*(8-len(ordered))
        geometry.extend(struct.pack("<8f",*xyz,*nor,*uv0))
        for i in (0,4):
            skin_bytes.extend(struct.pack("<4H",*mapped_ids[i:i+4]))
            skin_bytes.extend(struct.pack("<4f",*mapped_ws[i:i+4]))
    name_off=add_string("head_skinned_00")
    mat_off=add_string(f"{PREFIX}/materials/urban.ymat@skin")
    minimum=tuple(min(x[i] for x in head_pos) for i in range(3))
    maximum=tuple(max(x[i] for x in head_pos) for i in range(3))
    header=struct.pack("<4I6f2I",name_off,mat_off,
                       len(head_pos),len(head_idx),*(minimum+maximum),1,48)
    parts.append(header+geometry+skin_bytes+
                 struct.pack("<"+str(len(head_idx))+"I",*head_idx))
    allpositions.extend(head_pos)
    total_vertices+=len(head_pos)
    total_indices+=len(head_idx)
    if len(parts)!=12:
        raise ValueError("Female model is still incomplete")
    start=120+len(strings)
    # Legacy YDD has no required additional padding after strings.
    body=bytearray(start)
    body[120:start]=strings
    body.extend(struct.pack("<II16f",len(parts),1,*IDENTITY))
    for part in parts:body.extend(part)
    lo=tuple(min(v[i] for v in allpositions) for i in range(3))
    hi=tuple(max(v[i] for v in allpositions) for i in range(3))
    struct.pack_into("<IIQQQQ",body,0,4,1,40,120,start-120,start)
    struct.pack_into("<I",body,40,nameoffset)
    struct.pack_into("<IIII",body,52,1,len(parts),total_vertices,total_indices)
    struct.pack_into("<I6f",body,72,0xffffffff,*(lo+hi))
    struct.pack_into("<QQ",body,104,start,len(body)-start)
    data=pack_listfile(2,bytes(body),f"{PREFIX}/models/female_urban_01.ydd","ydd_skeletal")
    return data,{"sections":len(parts),"vertices":total_vertices,"triangles":total_indices//3,
                  "helper_affected_vertices":vertices_with_helpers,"remapped_influences":changed,
                 "head_vertices":len(head_pos),"head_triangles":len(head_idx)//3,
                 "head_source_sha256":hashlib.sha256(head_source.read_bytes()).hexdigest()}

def save(path,data,apply):
    if apply:
        path.parent.mkdir(parents=True,exist_ok=True)
        if path.exists() and path.read_bytes()!=data:
            raise FileExistsError("Refusing to overwrite changed generated asset: "+str(path))
        if not path.exists():path.write_bytes(data)

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--apply",action="store_true")
    args=ap.parse_args()
    doc,blob=read_glb(SOURCE)
    rig=decode(RIG.read_bytes())
    remap,mismatch=validate_rig(doc,rig)
    model,metrics=build_model(doc,blob,remap)
    model_path=BASE/"models/female_urban_01.ydd"
    save(model_path,model,args.apply)
    # The current MeshAsset loader auto-resolves a companion .skeleton.ymt.
    # The shared canonical skeleton is unchanged: this is a metadata-rebased alias.
    alias_path=f"{PREFIX}/models/female_urban_01.skeleton.ymt"
    skeleton_alias=native_ymt(RIG.read_bytes(),alias_path)
    save(BASE/"models/female_urban_01.skeleton.ymt",skeleton_alias,args.apply)
    result={"schema":"northstar.character.import-audit.v1",
        "model":model_path.relative_to(SHARED).as_posix(),"skeleton":"characters/humanoid/skeletons/female_base.ymt",
        "source_geometry_sha256":hashlib.sha256(SOURCE.read_bytes()).hexdigest(),
        "source_rig_joints":77,"target_rig_joints":71,
        "verified_joint_matches":61,"helper_joints_retargeted":16,
        "max_matching_joint_position_delta_m":mismatch,
        **metrics,"source_materials_verified":False,
        "skinning_gpu_visual_verified":False}
    if args.apply:
        path=BASE/"import_audit.json"
        path.write_text(json.dumps(result,indent=2)+"\n",encoding="utf8")
    print(json.dumps(result,ensure_ascii=False))

if __name__=="__main__":main()

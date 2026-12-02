#!/usr/bin/env python3
"""Assemble a source-backed, volumetric female NorthStar NPC.

Replaces a 886-vertex light-crowd shell with independent high-detail
garments, shoes, head and hair, mapped onto the common 71-joint native rig.
Only anatomical skin at neck/hands remains from the original base body.
RED4 facial/cloth/hair extra joints are projected to the nearest common
animated ancestor; their independent dynamics remain out of scope.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import shutil
import struct
import sys
import xml.etree.ElementTree as ET
import zlib

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.build_native_female_character import (
    read_glb,accessor,pack_listfile,IDENTITY,mul,rotate)
from tools.qa.import_cp77_humanoid_rigs import decode

SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
PREFIX="characters/humanoid/variants/female_urban_01"
VAR=SHARED/PREFIX
HD=VAR/"source/high_definition"
RIG=SHARED/"characters/humanoid/skeletons/female_base.ymt"
STAGE=ROOT.parent/"TMP/FemaleUrbanHD"
BASE_MODEL=VAR/"models/female_body_base.ydd"
OUT_MODEL=VAR/"models/female_urban_01.ydd"
MATERIAL_BASE=PREFIX+"/materials/hd_appearance.ymat@"
# Source RED4 female assets face -Z; NorthStar player/camera face +Z.
# Author a proper Y-axis 180-degree presentation basis in native YDD.
RED4_TO_NORTHSTAR=(-1.,0.,0.,0., 0.,1.,0.,0., 0.,0.,-1.,0., 0.,0.,0.,1.)
SOURCE_MODELS={
 "head":("h0_009_wa_c__young.glb",("face","face_details")),
 "sweater":("t1_024_pwa_tshirt__sweater.glb",(
       "sweater_body","sweater_sleeves","sweater_trim")),
 "vest":("t2_021_wa_vest__denim.glb",("vest_body","vest_trim")),
 "jeans":("l1_012_pwa_pants__jeans_tight.glb",("jeans",)),
 "sneakers":("s1_068_wa_shoe__sneakers.glb",(
       "sneakers_body","sneakers_details")),
 "hair":("../hair/modern_bob.glb",("hair",))
}
class Mesh:
 def __init__(self,name,slot,vertices,indices,notes=None):
  self.name=name
  self.slot=slot
  self.vertices=vertices
  self.indices=indices
  self.notes=notes or {}
  if not vertices or not indices or len(indices)%3:
   raise ValueError("Empty or misindexed mesh "+name)
  if len(vertices)>600_000 or len(indices)>2_000_000:
   raise ValueError("Unbounded mesh "+name)
  if min(indices)<0 or max(indices)>=len(vertices):
   raise ValueError("Mesh index outside vertex stream: "+name)

def target_skeleton(expected_count=71):
 joints=decode(RIG.read_bytes()).findall("./Skeleton/Joint")
 native={}
 world=[]
 for i,joint in enumerate(joints):
  a=joint.attrib
  p=tuple(float(a["t"+v]) for v in "xyz")
  q=tuple(float(a["q"+v]) for v in "xyzw")
  parent=int(a["parent_index"])
  if parent>=0:
   pp,pq=world[parent]
   shift=rotate(pq,p)
   p=tuple(pp[k]+shift[k] for k in range(3))
   q=mul(pq,q)
  world.append((p,q))
  native[a["name"]]=i
 if len(joints)!=expected_count or len(native)!=expected_count:
  raise ValueError("Native female skeleton changed")
 return joints,native,world

def read_source_glb(path,roles,native,world,extra_joint_mapper=None,bind_tolerance=.001):
 d,blob=read_glb(path)
 if len(d.get("skins",[]))!=1 or len(d.get("meshes",[]))!=len(roles):
  raise ValueError("Source skinned mesh count changed: "+path.name)
 skin=d["skins"][0]
 source_joints=skin["joints"]
 nodes=d["nodes"]
 parent={}
 for i,node in enumerate(nodes):
  for child in node.get("children",[]):
   if child in parent:raise ValueError("Multiple glTF parents")
   parent[child]=i
 shared=[]
 for node_idx in source_joints:
  node=nodes[node_idx]
  name=node.get("name")
  if name in native:
   loc=node.get("translation")
   if loc is None:raise ValueError("Missing source bind pose node "+name)
   delta=math.dist(loc,world[native[name]][0])
   if delta>bind_tolerance:
    raise ValueError("Source and native bind pose diverge "+
       path.name+" "+name+" "+str(delta))
   shared.append((name,delta))
 if not shared:raise ValueError("No shared rig joints in "+path.name)
 head=native["Head"]
 mapping=[]
 fallback=set()
 for node_idx in source_joints:
  at=node_idx
  candidate=None
  while at is not None:
   name=nodes[at].get("name","")
   if name in native:
    candidate=native[name]
    break
   at=parent.get(at)
  if candidate is None and extra_joint_mapper is not None:
   candidate=extra_joint_mapper(nodes[node_idx],path,native,world)
  if candidate is None:
   label=nodes[node_idx].get("name","?")
   fallback.add(label)
   # Exported RED4 GLBs flatten transform nodes, so extra muscle,
   # face and strand joints lose their native parent relation.
   # Resolve anatomical placement from source world-space bind positions.
   if (path.name.startswith("h0_") or "modern_bob" in path.name.lower()
       or path.name.lower().startswith("hh_")):
    candidate=head
   else:
    point=nodes[node_idx].get("translation")
    if point is None:raise ValueError("Cannot retarget missing bind position "+label)
    if "pants" in str(path).lower():
     allowed=("Hips","LeftUpLeg","LeftLeg","LeftFoot",
              "RightUpLeg","RightLeg","RightFoot")
    elif "shoe" in str(path).lower():
     allowed=("LeftLeg","LeftFoot","LeftToeBase",
              "RightLeg","RightFoot","RightToeBase")
    else:
     allowed=("Hips","Spine","Spine1","Spine2","Spine3",
              "LeftShoulder","LeftArm","LeftForeArm","LeftHand",
              "RightShoulder","RightArm","RightForeArm","RightHand",
              "Neck")
    subset=[name for name in allowed if name in native]
    if label.startswith("l_"):
     subset=[name for name in subset if "Right" not in name]
    elif label.startswith("r_"):
     subset=[name for name in subset if "Left" not in name]
    if not subset:raise ValueError("No compatible retarget joints")
    candidate=min((native[name] for name in subset),
       key=lambda i:math.dist(point,world[i][0]))
  mapping.append(candidate)
 meshes=[]
 for mesh,role in zip(d["meshes"],roles):
  if len(mesh["primitives"])!=1:raise ValueError("Unexpected GLB primitive count")
  pr=mesh["primitives"][0]
  attrs=pr["attributes"]
  required={"POSITION","NORMAL","TEXCOORD_0","JOINTS_0","WEIGHTS_0"}
  if not required.issubset(attrs):raise ValueError("Missing skinned UV/NORMAL "+role)
  positions=accessor(d,blob,attrs["POSITION"])
  normals=accessor(d,blob,attrs["NORMAL"])
  uvs=accessor(d,blob,attrs["TEXCOORD_0"])
  joint0=accessor(d,blob,attrs["JOINTS_0"])
  weight0=accessor(d,blob,attrs["WEIGHTS_0"])
  second="JOINTS_1" in attrs
  joint1=accessor(d,blob,attrs["JOINTS_1"]) if second else [(0,0,0,0)]*len(positions)
  weight1=accessor(d,blob,attrs["WEIGHTS_1"]) if second else [(0.,0.,0.,0.)]*len(positions)
  count=len(positions)
  if any(len(a)!=count for a in (normals,uvs,joint0,weight0,joint1,weight1)):
   raise ValueError("Corrupt vertex attribute streams "+role)
  vertices=[]
  mapped_weight=0.
  for p,n,uv,j0,w0,j1,w1 in zip(
          positions,normals,uvs,joint0,weight0,joint1,weight1):
   if not all(math.isfinite(v) for v in tuple(p)+tuple(n)+tuple(uv)+
          tuple(w0)+tuple(w1)):
    raise ValueError("Non-finite original vertex "+role)
   influences={}
   for j,w in zip(tuple(j0)+tuple(j1),tuple(w0)+tuple(w1)):
    if not 0<=j<len(mapping) or not 0<=w<=1:
     raise ValueError("Invalid source skin weights "+role)
    if w>0:
     dest=mapping[j]
     if dest!=native.get(nodes[source_joints[j]]["name"],-1):
      mapped_weight+=w
     influences[dest]=influences.get(dest,0.)+w
   total=sum(influences.values())
   if not .985<=total<=1.015:
    raise ValueError("Unnormalized GLB weights "+role+" "+str(total))
   best=sorted(influences.items(),key=lambda x:-x[1])[:8]
   denom=sum(w for j,w in best)
   ids=[j for j,w in best]+[0]*(8-len(best))
   ws=[w/denom for j,w in best]+[0.]*(8-len(best))
   vertices.append((tuple(p),tuple(n),tuple(uv),ids,ws))
  inds=[i[0] for i in accessor(d,blob,pr["indices"])]
  meshes.append(Mesh(role+"_skinned",role,vertices,inds,{
   "source":path.name,
   "shared_joints":len(shared),
   "max_bind_delta_m":max(v for n,v in shared),
   "source_joint_count":len(source_joints),
   "mapped_extra_weight_per_vertex":mapped_weight/max(count,1),
   "nonmatching_roots":sorted(fallback),
   "hair_fidelity_unverified":("hair" in role.lower() and mapped_weight/max(count,1)>0.02),
   "original_strand_rig_preserved":not ("hair" in role.lower() and mapped_weight/max(count,1)>0.02)}))
 return meshes

def from_base_body():
 file=BASE_MODEL.read_bytes()
 if file[:4]!=b"NEF8":raise ValueError("Native base body NEF8 missing")
 compressed,size=struct.unpack_from("<QQ",file,16)
 body=zlib.decompress(file[-compressed:],-15)
 if len(body)!=size:raise ValueError("Base body decoded length mismatch")
 start=struct.unpack_from("<Q",body,32)[0]
 count=struct.unpack_from("<I",body,56)[0]
 if count<11:raise ValueError("Base body missing anatomy sections")
 cursor=start+72
 result=[]
 for section in range(count):
  mo,mat_offset,nv,ni,*_=struct.unpack_from("<4I6f2I",body,cursor)
  name=body[120+mo:body.index(b"\0",120+mo)].decode("utf8")
  cursor+=48
  values=[]
  for i in range(nv):
   p=struct.unpack_from("<8f",body,cursor+32*i)
   o=cursor+32*nv+48*i
   j0=struct.unpack_from("<4H",body,o)
   w0=struct.unpack_from("<4f",body,o+8)
   j1=struct.unpack_from("<4H",body,o+24)
   w1=struct.unpack_from("<4f",body,o+32)
   values.append((p[:3],p[3:6],p[6:8],list(j0+j1),list(w0+w1)))
  cursor+=nv*80
  indices=list(struct.unpack_from("<"+str(ni)+"I",body,cursor))
  cursor+=ni*4
  if name=="section_01":
   result.append(Mesh("neck_skinned","neck",values,indices,{"source":"base_body"}))
  if name=="section_10":
   # Only exposed hands. Remove overlapping underlying forearm/garment skin.
   selected=[]
   for i in range(0,len(indices),3):
    tri=indices[i:i+3]
    cx=sum(values[j][0][0] for j in tri)/3
    if abs(cx)>=0.36:
     selected+=tri
   if len(selected)<60:raise ValueError("No exposed original hand triangles")
   remap={}
   used=[]
   remapped=[]
   for idx in selected:
    if idx not in remap:
     remap[idx]=len(used)
     used.append(values[idx])
    remapped.append(remap[idx])
   result.append(Mesh("hands_skinned","hands",used,remapped,{
       "source":"base_body","culling":"exclude covered upper forearms",
       "original_triangles":len(indices)//3}))
 if len(result)!=2:raise ValueError("Missing high-quality skin hand and neck")
 return result

def mesh_to_authored_coordinates(p):
 # RED4 source positions and the 71-joint source YMT are in the SAME
 # skeleton space. Native YDD uses RY180 mesh_to_skeleton to face +Z.
 # Pre-rotate vertex positions/normals by its inverse so LBS sees the
 # correct LeftHand/RightHand bind coordinates. Without this, finger
 # skinning can stretch adjacent vertices by over 100x.
 return (-p[0],p[1],-p[2])

def pack(meshes, model_name="female_urban_01", joint_count=71):
 strings=bytearray()
 def add(s):
  i=len(strings)
  strings.extend(s.encode("utf8")+b"\0")
  return i
 root_name=add(model_name)
 entries=[]
 bmin=[math.inf]*3
 bmax=[-math.inf]*3
 nv_total=ni_total=0
 report=[]
 for mesh in meshes:
  name_off=add(mesh.name)
  # A source-authored inner layer can reuse an EXISTING original YMAT
  # without mutating the package member ABI or duplicating PBR textures.
  material_ref=mesh.notes.get("native_material_ref",MATERIAL_BASE+mesh.slot)
  if not material_ref.startswith("characters/") or ".ymat@" not in material_ref:
   raise ValueError("Unsafe skinned material reference")
  mat_off=add(material_ref)
  vbuf=bytearray()
  sbuf=bytearray()
  for orig_p,orig_n,uv,joints,weights in mesh.vertices:
   p=mesh_to_authored_coordinates(orig_p)
   n=mesh_to_authored_coordinates(orig_n)
   if len(joints)!=8 or len(weights)!=8:
    raise ValueError("Invalid native skin palette length")
   if not all(0<=k<joint_count for k in joints):
    raise ValueError("Index references non-native bone")
   if abs(sum(weights)-1.)>.008:
    raise ValueError("Skinning weights are not normalized")
   for k in range(3):
    bmin[k]=min(bmin[k],p[k])
    bmax[k]=max(bmax[k],p[k])
   vbuf.extend(struct.pack("<8f",*(p+n+uv)))
   sbuf.extend(struct.pack("<4H4f4H4f",
      *joints[:4],*weights[:4],*joints[4:],*weights[4:]))
  nv=len(mesh.vertices)
  ni=len(mesh.indices)
  lo=[min(mesh_to_authored_coordinates(v[0])[j] for v in mesh.vertices) for j in range(3)]
  hi=[max(mesh_to_authored_coordinates(v[0])[j] for v in mesh.vertices) for j in range(3)]
  entry=struct.pack("<4I6f2I",name_off,mat_off,nv,ni,
                     *(lo+hi),1,48)
  entries.append(entry+vbuf+sbuf+
                 struct.pack("<"+str(ni)+"I",*mesh.indices))
  nv_total+=nv
  ni_total+=ni
  report.append({"name":mesh.name,"material":material_ref,
   "vertices":nv,"triangles":ni//3,
   "bounds_m":[lo,hi],**mesh.notes})
 start=120+len(strings)
 body=bytearray(start)
 body[120:start]=strings
 body.extend(struct.pack("<II16f",len(entries),1,*RED4_TO_NORTHSTAR))
 for item in entries:body.extend(item)
 struct.pack_into("<IIQQQQ",body,0,4,1,40,120,start-120,start)
 struct.pack_into("<I",body,40,root_name)
 struct.pack_into("<IIII",body,52,1,len(entries),nv_total,ni_total)
 struct.pack_into("<I6f",body,72,0xffffffff,*(bmin+bmax))
 struct.pack_into("<QQ",body,104,start,len(body)-start)
 return pack_listfile(2,bytes(body),
    PREFIX+"/models/"+model_name+".ydd","ydd_skeletal"),report

def validate_inputs():
 for f in ("hd_appearance.ymat","hd_appearance.ytd",
           "hd_appearance.ymat.xml","hd_material_audit.json"):
  if not (STAGE/f).is_file():raise FileNotFoundError(STAGE/f)
 if not BASE_MODEL.is_file():raise FileNotFoundError(BASE_MODEL)
 if not RIG.is_file():raise FileNotFoundError(RIG)

def digest(path):
 return hashlib.sha256(path.read_bytes()).hexdigest()

def make_report(meshes,parts,native):
 return {"schema":"northstar.character.high-definition-import.v1",
  "character":"female_urban_01",
  "native_skeleton":"characters/humanoid/skeletons/female_base.ymt",
  "native_joint_count":len(native),
  "native_model":PREFIX+"/models/female_urban_01.ydd",
  "native_ymat":PREFIX+"/materials/hd_appearance.ymat",
  "native_ytd":PREFIX+"/textures/hd_appearance.ytd",
  "source":{
   key:{"file":str((HD/"models"/name).relative_to(VAR)) if key!="hair"
                 else "source/hair/modern_bob.glb",
       "sha256":digest((HD/"models"/name) if key!="hair"
                    else VAR/"source/hair/modern_bob.glb")}
   for key,(name,_) in SOURCE_MODELS.items()},
  "parts":parts,
  "part_count":len(parts),
  "vertex_count":sum(a["vertices"] for a in parts),
  "triangle_count":sum(a["triangles"] for a in parts),
  "light_crowd_impostor_removed":True,
  "original_body_kept_as_source":True,
  "original_face_and_clothing_geometry":True,
  "original_high_detail_source_textures":True,
  "RED4_dynamic_facial_joint_parity":False,
  "RED4_dynamic_hair_joint_parity":False,
  "full_locomotion_graph_verified":False,
  "gpu_visual_verified":False,
  "mesh_to_skeleton_bind_corrected":True,
  "vertex_and_normal_space":"inverse RY180 pretransform to match native mesh_to_skeleton"}

def atomic(src,dest):
 dest.parent.mkdir(parents=True,exist_ok=True)
 tmp=dest.with_name(dest.name+".hd_pending")
 shutil.copy2(src,tmp)
 os.replace(tmp,dest)

def install(report):
 backup=STAGE/"backup_before_hd_install"
 backup.mkdir(exist_ok=True)
 saved={
  "models/female_urban_01.ydd",
  "female_urban_01.character.json","assembly.json",
  "import_audit.json","appearance_audit.json",
  "composite_import_audit.json"}
 for rel in sorted(saved):
  p=VAR/rel
  if p.is_file() and not (backup/rel).exists():
   atomic(p,backup/rel)
 profile=SHARED/"characters/female_urban_01/character.xml"
 if not (backup/"character.xml").exists():
  atomic(profile,backup/"character.xml")
 # Preserve previous crowd geometry as an alternate, not as active player.
 if not (VAR/"models/female_urban_01_crowd_legacy.ydd").exists():
  atomic(backup/"models/female_urban_01.ydd",
      VAR/"models/female_urban_01_crowd_legacy.ydd")
 for name,folder in (
    ("female_urban_01.ydd","models"),
    ("hd_appearance.ytd","textures"),
    ("hd_appearance.ymat","materials"),
    ("hd_appearance.ymat.xml","materials"),
    ("hd_material_audit.json","")):
  atomic(STAGE/name,VAR/folder/name)
 audit=VAR/"hd_import_audit.json"
 audit.write_text(json.dumps(report,indent=2,ensure_ascii=False)+"\n",
                 encoding="utf8")
 assembly={
  "schema":"northstar.character.assembly.v1",
  "id":"female_urban_01","quality":"native-source-high-definition",
  "runtimeModel":report["native_model"],
  "skeleton":report["native_skeleton"],
  "nativeJointCount":len(decode(RIG.read_bytes()).findall("./Skeleton/Joint")),
  "parts":[{"slot":r["name"],"material":r["material"],
    "vertices":r["vertices"],"triangles":r["triangles"]}
   for r in report["parts"]],
  "materialLibrary":report["native_ymat"],
  "textureDictionary":report["native_ytd"],
  "animationCatalog":PREFIX+"/animations/animations.xml",
  "availableStates":["idle","walk","walk_backward","run","sprint","jump","fall","land_soft","land_medium","land_hard"],
  "hairAttachedTo":"Head",
  "source_extra_joint_policy":"nearest native ancestor",
  "facialMorphAnimationSupported":False,
  "strandDynamicsSupported":False,
  "fullAnimationGraphVerified":False,
  "gpuVisualVerified":False}
 (VAR/"assembly.json").write_text(json.dumps(assembly,indent=2)+"\n",
                                  encoding="utf8")
 descriptor_path=VAR/"female_urban_01.character.json"
 descriptor=json.loads(descriptor_path.read_text("utf8"))
 descriptor["appearance"]["material"]=report["native_ymat"]
 descriptor["appearance"]["textures"]=report["native_ytd"]
 descriptor["appearance"]["hair_material"]=MATERIAL_BASE+"hair"
 descriptor["authoring"]["source_geometry"]=(str(len(report["parts"]))+
   " source-backed high-definition volumetric skinned parts")
 descriptor["authoring"]["materials"]="RED4 original face, fabric and global normal maps; full multilayer shading pending"
 descriptor["authoring"]["runtime_gpu_skinning_verified"]=False
 descriptor["composite_manifest"]=PREFIX+"/hd_import_audit.json"
 descriptor["assembly"]=PREFIX+"/assembly.json"
 descriptor_path.write_text(json.dumps(descriptor,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
 parsed=ET.parse(profile)
 resources=parsed.getroot().find("Resources")
 resources.set("material",report["native_ymat"])
 resources.set("textures",report["native_ytd"])
 resources.set("assembly",PREFIX+"/assembly.json")
 ET.indent(parsed,space="  ")
 parsed.write(profile,encoding="utf8",xml_declaration=True)
 (VAR/"import_audit.json").write_text(json.dumps({
   "schema":report["schema"],"model":report["native_model"],
   "vertices":report["vertex_count"],"triangles":report["triangle_count"],
   "mesh_sections":report["part_count"],"full_visual_verified":False
 },indent=2)+"\n",encoding="utf8")
 (VAR/"appearance_audit.json").write_text(
  (STAGE/"hd_material_audit.json").read_text("utf8"),encoding="utf8")
 print("INSTALLED HD",report["vertex_count"],"verts",
       report["triangle_count"],"tris",report["part_count"],"parts")

def main():
 parser=argparse.ArgumentParser()
 parser.add_argument("--apply",action="store_true")
 opts=parser.parse_args()
 validate_inputs()
 joints,native,world=target_skeleton()
 meshes=from_base_body()
 for key,(filename,roles) in SOURCE_MODELS.items():
  source=VAR/"source/hair/modern_bob.glb" if key=="hair" else HD/"models"/filename
  new=read_source_glb(source,roles,native,world)
  meshes.extend(new)
 if len(meshes)!=13:raise ValueError("Expected 13 detailed sections")
 data,parts=pack(meshes)
 STAGE.mkdir(parents=True,exist_ok=True)
 (STAGE/"female_urban_01.ydd").write_bytes(data)
 report=make_report(meshes,parts,native)
 (STAGE/"hd_import_audit.json").write_text(
  json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
 if opts.apply:install(report)
 print(json.dumps({"ok":True,"installed":opts.apply,
  "parts":len(parts),"vertices":report["vertex_count"],
  "triangles":report["triangle_count"],
  "source_bones":{k:sum(p["source_joint_count"]
      for p in parts if p.get("source")==(
          filename if k!="hair" else "modern_bob.glb"))
         for k,(filename,_) in SOURCE_MODELS.items()}},ensure_ascii=False))

if __name__=="__main__":main()

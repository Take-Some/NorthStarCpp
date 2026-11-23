#!/usr/bin/env python3
"""Cook ORIGINAL Unreal 5.8 GeometryScript SkeletalMesh + per-vertex skin
weights (not substitute models) to native NorthStar skinned YDD v4.
Original per-corner UVs/normals, source materials, all 12 source meshes.
"""
from __future__ import annotations
import gzip,hashlib,json,math,re,struct,sys,zlib
from pathlib import Path
from collections import defaultdict
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.qa.build_native_female_character import pack_listfile
from tools.qa.import_cp77_humanoid_rigs import decode
from tools.qa.install_native_humanoid_skeletons import native_ymt
from tools.import_actionrpg_animations import skeleton_ymlike, envelope
P=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
A=P/"assets"
M=P/"migration"
EXPORT=M/"exports"/"skeletal_geometry"
OUTPUT=M/"original_skinned_cook_report.json"
IDENTITY=(1.,0.,0.,0.,0.,1.,0.,0.,0.,0.,1.,0.,0.,0.,0.,1.)
RIGS={
 "Characters/": "player_mannequin",
 "Enemy/Enemy_Great_Spider/": "greater_spider",
 "Enemy/Enemy_Gruntling_Guardian/": "gruntling_guardian"
}
def once(path,body):
 path.parent.mkdir(parents=True,exist_ok=True)
 if path.exists():
  if path.read_bytes()!=body:
   raise FileExistsError("Refusing to overwrite changed YDD or YMT: "+str(path))
 else:path.write_bytes(body)
def meter(v):
 # Unreal (X forward,Y right,Z up) -> NorthStar (X forward,Y up,Z right negative)
 return (float(v[0])/100.,float(v[2])/100.,-float(v[1])/100.)
def normal(v):
 return (float(v[0]),float(v[2]),-float(v[1]))
def custom_rig(bones,logical):
 records=[]
 for i,b in enumerate(bones):
  local=b["local"]
  x,y,z=local["translation_cm"]
  qx,qy,qz,qw=local["rotation_xyzw"]
  parent=int(b["parent_index"])
  if parent==-1:
   # Original UE FBX conversion gives the parent root a -90deg X basis.
   q=(-2**-.5,0.,0.,2**-.5)
  else:
   # Same transform as the original 53 imported YCD clips' bind poses.
   q=(qx,-qy,qz,-qw)
  records.append((b["name"],parent,
     (x/100.,-y/100.,z/100.),q,tuple(local["scale"])))
 return skeleton_ymlike(records,logical)
def source_to_native(path):
 value=path.strip("/").removeprefix("Game/")
 stem=value.replace("/","__")
 if not re.fullmatch(r"[A-Za-z0-9_]+",stem):
  raise ValueError("Unsafe source mesh name "+path)
 return "characters/unreal/models/"+stem+".ydd"
def source_materials(data):
 result=[]
 for entry in data["materials"]:
  src=entry["ue_material"].split(".",1)[0]
  path=src.removeprefix("/Game/")
  material="materials/unreal_sources/"+path+".ymat"
  if not (A/material).is_file():
   raise FileNotFoundError("Original Unreal YMAT missing "+material)
  result.append(material+"@"+Path(path).name)
 return result
def accepted_native_skeleton_schema(raw,logical):
 packed_size=struct.unpack_from("<Q",raw,16)[0]
 xml=zlib.decompress(raw[-packed_size:],-15)
 old=b"northstar.unreal.glb_joint_hierarchy.v1"
 if xml.count(old)!=1:raise ValueError("Unexpected source skeleton XML schema; no blind rewrites")
 native=xml.replace(old,b"northstar.pc.joint_hierarchy.v1")
 fixed=envelope(10,native,logical,"ymt_skeleton")
 if len(decode(fixed).findall("./Skeleton/Joint"))!=len(decode(raw).findall("./Skeleton/Joint")):
  raise ValueError("Skeleton hierarchy lost during schema canonicalization")
 return fixed

def update_owned_ymt(companion,previous,canonical):
 if companion.is_file() and companion.read_bytes()==previous:
  backup=companion.with_suffix(".ymt.before_schema_fix.bak")
  if not backup.exists():backup.write_bytes(previous)
  elif backup.read_bytes()!=previous:raise FileExistsError("Rig backup changed "+str(backup))
  companion.write_bytes(canonical)
 else:
  once(companion,canonical)

def native_rig(data,model_logical):
 bones=data["bones"]
 model_file=A/model_logical
 companion=model_file.with_suffix(".skeleton.ymt")
 category=data["source_asset"].strip("/").removeprefix("Game/")
 template=None
 for key,name in RIGS.items():
  if category.startswith(key):
   path=A/"characters"/"unreal"/"rigs"/(name+".ymt")
   if path.is_file():
    joints=decode(path.read_bytes()).findall("./Skeleton/Joint")
    if [x.get("name")for x in joints]==[x["name"]for x in bones]:
     template=path
   break
 logical=companion.relative_to(A).as_posix()
 if template:
  result=native_ymt(template.read_bytes(),logical)
  rig_status="original_animation_ymt_exact_joint_order"
  rig_reference=template.relative_to(A).as_posix()
 else:
  result=custom_rig(bones,logical)
  rig_status="source_unreal_geometry_bone_hierarchy"
  rig_reference=logical
 canonical=accepted_native_skeleton_schema(result,logical)
 update_owned_ymt(companion,result,canonical)
 if len(decode(companion.read_bytes()).findall("./Skeleton/Joint"))!=len(bones):
  raise ValueError("Wrong native bone count")
 return rig_reference,rig_status,logical

def cook_one(file):
 d=json.loads(gzip.decompress(file.read_bytes()))
 if d.get("schema")!="northstar.unreal.skeletal_geometry.v1" or d.get("lod")!=0:
  raise ValueError("Not authenticated original Unreal LOD0 source")
 logical=source_to_native(d["source_asset"])
 materials=source_materials(d)
 bones=d["bones"]
 if not 1<=len(bones)<=2048 or len(d["vertices"])!=d["num_vertices"]:
  raise ValueError("Original source bone/vertex metadata mismatch")
 per_material=defaultdict(list)
 for triangle in d["triangles"]:
  corner_indices,matid,uvs,normals=triangle
  if matid<0 or matid>=len(materials) or len(set(corner_indices))!=3:
   raise ValueError("Unmatched source material slot / collapsed triangle")
  per_material[matid].append((corner_indices,uvs,normals))
 parts=[]
 names=bytearray()
 def add_string(value):
  off=len(names)
  names.extend(value.encode("utf8")+b"\0")
  return off
 name_off=add_string(Path(logical).stem)
 total_verts=total_indices=0
 all_pos=[]
 weight_max_error=0.
 uv_seams=0
 for matid,source_faces in sorted(per_material.items()):
  head_name=add_string("source_material_slot_"+str(matid))
  head_material=add_string(materials[matid])
  vertices=bytearray()
  skin=bytearray()
  indices=[]
  used={}
  positions=[]
  for ids,uvs,normals in source_faces:
   for corner,vertex_index in enumerate(ids):
    if not 0<=vertex_index<len(d["vertices"]):
     raise ValueError("Original triangle references missing source vertex")
    pos,weights=d["vertices"][vertex_index]
    uv=[float(x)for x in uvs[corner]]
    nor=normal(normals[corner])
    if not all(math.isfinite(x)for x in (*uv,*nor)):
     raise ValueError("Nonfinite original corner normal or texture coordinates")
    key=(vertex_index,struct.pack("<5f",*nor,*uv))
    if key in used:
     indices.append(used[key]);continue
    new_index=len(positions)
    if new_index>200000:raise ValueError("Original character exceeds native vertex budget")
    used[key]=new_index
    xyz=meter(pos)
    positions.append(xyz)
    vertices.extend(struct.pack("<8f",*xyz,*nor,*uv))
    # Source UE reports several zero-weight entries; discard only zeros.
    influences=defaultdict(float)
    for bone,w in weights:
     if not isinstance(bone,int) or not 0<=bone<len(bones) or not math.isfinite(w) or w<0:
      raise ValueError("Original skin bone index or weight invalid")
     if w>0:influences[bone]+=w
    total=sum(influences.values())
    weight_max_error=max(weight_max_error,abs(1.-total))
    if not .98<=total<=1.02 or len(influences)>8:
     raise ValueError("Unnormalized / >8-influence original UE vertex")
    ordered=sorted(influences.items(),key=lambda k:(-k[1],k[0]))
    joints=[i for i,_ in ordered]+[0]*(8-len(ordered))
    wts=[w/total for _,w in ordered]+[0.]*(8-len(ordered))
    for start in (0,4):
     skin.extend(struct.pack("<4H",*joints[start:start+4]))
     skin.extend(struct.pack("<4f",*wts[start:start+4]))
    indices.append(new_index)
  if len(vertices)!=32*len(positions) or len(skin)!=48*len(positions):
   raise ValueError("Incorrect native YDD planar skin stream")
  lo=tuple(min(x[i]for x in positions)for i in range(3))
  hi=tuple(max(x[i]for x in positions)for i in range(3))
  part=struct.pack("<4I6f2I",head_name,head_material,
                   len(positions),len(indices),*(lo+hi),1,48)
  part+=vertices+skin+struct.pack("<"+str(len(indices))+"I",*indices)
  parts.append(part)
  all_pos.extend(positions)
  total_verts+=len(positions)
  total_indices+=len(indices)
 if total_indices!=3*d["num_triangles"] or not parts or len(parts)>128:
  raise ValueError("Lost original UE source triangle/material sections")
 start=120+len(names)
 body=bytearray(start)
 body[120:start]=names
 body.extend(struct.pack("<II16f",len(parts),1,*IDENTITY))
 for part in parts:body.extend(part)
 low=tuple(min(p[i]for p in all_pos)for i in range(3))
 high=tuple(max(p[i]for p in all_pos)for i in range(3))
 struct.pack_into("<IIQQQQ",body,0,4,1,40,120,start-120,start)
 struct.pack_into("<I",body,40,name_off)
 struct.pack_into("<IIII",body,52,1,len(parts),total_verts,total_indices)
 struct.pack_into("<I6f",body,72,0xffffffff,*(low+high))
 struct.pack_into("<QQ",body,104,start,len(body)-start)
 cooked=pack_listfile(2,bytes(body),logical,"ydd_skeletal")
 model_file=A/logical
 once(model_file,cooked)
 rig_ref,rig_status,companion=native_rig(d,logical)
 return {"source":d["source_asset"],"model":logical,"skeleton":rig_ref,
         "companion":companion,"bones":len(bones),"source_vertices":d["num_vertices"],
         "native_corner_split_vertices":total_verts,"source_triangles":d["num_triangles"],
         "native_triangles":total_indices//3,"source_material_slots":len(materials),
         "native_sections":len(parts),"rig_status":rig_status,
         "max_original_normalization_error":weight_max_error,
         "source_sha256":hashlib.sha256(gzip.decompress(file.read_bytes())).hexdigest(),
         "cooked_sha256":hashlib.sha256(cooked).hexdigest()}
def main():
 files=sorted(EXPORT.glob("*.json.gz"))
 if len(files)!=12:raise ValueError("Expected precisely 12 original UE SkeletalMeshes")
 cooked=[cook_one(file)for file in files]
 report={
 "schema":"northstar.actionrpg.original_skeletal_meshes.v1",
 "source":str(EXPORT),"source_total":len(files),
 "source_skeletal_meshes_with_weights":len(cooked),
 "source_triangles":sum(x["source_triangles"]for x in cooked),
 "cooked_native_ydd":len(cooked),
 "native_total_vertices":sum(x["native_corner_split_vertices"]for x in cooked),
 "native_original_material_slots":sum(x["source_material_slots"]for x in cooked),
 "animation_rig_joint_order_compatible":sum(x["rig_status"].startswith("original_animation")for x in cooked),
 "meshes":cooked,
 "limitations":["GPU skinning visual acceptance is still pending",
 "Original animation clips not automatically connected to each mesh",
 "Character appearance/material screenshot parity not yet inspected"]}
 OUTPUT.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
 print(json.dumps({"status":"COOKED","meshes":len(cooked),
       "original_triangles":report["source_triangles"],
       "matched_53_YCD_animation_rig_order":report["animation_rig_joint_order_compatible"],
       "report":str(OUTPUT)},ensure_ascii=False,indent=2))
if __name__=="__main__":main()

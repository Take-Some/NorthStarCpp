#!/usr/bin/env python3
"""Rebuild original ActionRPG StaticMesh YDR directly from UE GeometryScript LOD0.
No FBX/glTF conversion. Preserve original vertex positions, UV0, normals,
triangle material IDs, and existing YDR paths / per-instance variants.
"""
import gzip,hashlib,json,math,struct,sys
from collections import defaultdict
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT))
from tools.rebind_actionrpg_materials import write_ydr
from tools.dev.cp77_glb_parts_to_ydr import verify_parts
P=ROOT.parent/"Projects/ActionRPG_NorthStar";M=P/"migration";A=P/"assets"
REPORT=M/"direct_static_geometry_cook_report.json"
BACKUP=M/"backups_before_direct_unreal_static_geometry"
NEUTRAL="materials/unreal/import_unresolved.ymat@unresolved"
def position(v):
 return float(v[0])/100,float(v[2])/100,-float(v[1])/100
def unit_normal(v):
 p=float(v[0]),float(v[2]),-float(v[1])
 n=math.hypot(*p)
 if n<1e-10:raise ValueError("Zero Unreal corner normal")
 return tuple(x/n for x in p)
def decode(record):
 f=M/record["file"];raw=gzip.decompress(f.read_bytes())
 if hashlib.sha256(raw).hexdigest()!=record["source_sha256"]:
  raise ValueError("Original Unreal geometry source SHA mismatch")
 d=json.loads(raw)
 if d["schema"]!="northstar.unreal.source_static_geometry_direct.v1" or d["source_asset"]!=record["source"]:
  raise ValueError("Original source StaticMesh identity mismatch")
 return d
def cook_sections(d):
 bucket=defaultdict(list)
 for face in d["triangles"]:
  ids,material,uv,normals=face
  if len(ids)!=3 or len(set(ids))!=3 or min(ids)<0 or max(ids)>=len(d["positions_cm"]) or len(uv)!=3 or len(normals)!=3:
   raise ValueError("Invalid source UE triangle")
  bucket[int(material)].append(face)
 if sum(map(len,bucket.values()))!=d["num_triangles"]:
  raise ValueError("Missing source UE triangles")
 parts=[]
 for mat,faces in sorted(bucket.items()):
  used={};vertices=[];indices=[]
  for ids,_,uvs,normals in faces:
   for corner,source_idx in enumerate(ids):
    p=position(d["positions_cm"][source_idx])
    n=unit_normal(normals[corner]);uv=tuple(map(float,uvs[corner]))
    if len(uv)!=2 or not all(math.isfinite(x)for x in (*p,*n,*uv)):
     raise ValueError("Nonfinite source UE vertex/UV")
    key=source_idx,struct.pack("<5f",*n,*uv)
    if key not in used:
     used[key]=len(vertices)
     vertices.append((*p,*n,*uv))
    indices.append(used[key])
  parts.append({"name":"ue_original_slot_"+str(mat),"material_id":mat,
                "vertices":vertices,"indices":indices})
 return parts
def metrics(parts):
 lo=[float("inf")]*3;hi=[float("-inf")]*3;maximum=0.;count=0
 for part in parts:
  v=[x[:3]for x in part["vertices"]];ids=part["indices"]
  for p in v:
   for k in range(3):lo[k]=min(lo[k],p[k]);hi[k]=max(hi[k],p[k])
  for i in range(0,len(ids),3):
   a,b,c=[v[ids[i+j]] for j in range(3)]
   maximum=max(maximum,math.dist(a,b),math.dist(b,c),math.dist(c,a))
  count+=len(ids)//3
 return lo,hi,maximum,count
def material_binding(package,mapping):
 package=package.split(".",1)[0]
 if package in mapping:return mapping[package]
 if package.startswith("/Game/"):
  raise FileNotFoundError("Uncooked source UE material: "+package)
 return NEUTRAL
def checked_geometry(independent,parts):
 lo,hi,max_edge,tri=metrics(parts)
 if tri!=independent["triangles"] or abs(max_edge-independent["max_triangle_edge_m"])>1e-4 or any(
  abs(lo[k]-independent["bounds_min"][k])>1e-4 or
  abs(hi[k]-independent["bounds_max"][k])>1e-4 for k in range(3)):
  raise ValueError("Native geometry fails independent ORIGINAL UE GeometryScript check")
 return lo,hi,max_edge
def prepare():
 exported=json.loads((M/"direct_static_geometry_export_report.json").read_text("utf8"))
 audits=json.loads((M/"ue_independent_static_geom_audit.json").read_text("utf8"))
 reb=json.loads((M/"rebound_static_materials.json").read_text("utf8"))
 known=json.loads((M/"native_source_materials.json").read_text("utf8"))
 if exported["total"]!=37 or len(exported["rows"])!=37 or any(
  r["status"]!="exported"for r in exported["rows"]):
  raise ValueError("Original UE direct geometry exports incomplete")
 original={r["name"]:r for r in audits["rows"]}
 maps={r["unreal_material"]:r["native_reference"]for r in known["materials"]}
 payloads={};rows=[]
 for record in exported["rows"]:
  source=record["source"];d=decode(record);parts=cook_sections(d)
  bounds=checked_geometry(original[source],parts)
  old=reb["models"][source]
  materials=d["source_materials"]
  defaults=[material_binding(materials[s["material_id"]]["ue_material"],maps)
            for s in parts]
  native=old["native_mesh"]
  if not native.startswith("models/unreal/") or not native.endswith(".ydr"):
   raise ValueError("Unsafe original UE YDR path")
  payloads[native]=(write_ydr(Path(native).stem,parts,defaults),defaults,source)
  variants=[]
  for variation in old.get("source_variations",[]):
   target=variation["variant_native_mesh"]
   if target==native:continue
   overrides=variation["source_materials"]
   refs=[]
   for part,fallback in zip(parts,defaults):
    n=part["material_id"]
    refs.append(material_binding(overrides[n],maps) if
       n<len(overrides) and overrides[n] else fallback)
   blob=write_ydr(Path(target).stem,parts,refs)
   if target in payloads and payloads[target][0]!=blob:
    raise ValueError("Conflicting material variants reuse same YDR path")
   payloads[target]=(blob,refs,source);variants.append(target)
  rows.append({"source":source,"source_sha256":record["source_sha256"],
   "source_lod0_triangles":d["num_triangles"],"native_sections":len(parts),
   "original_ue_bounds":[bounds[0],bounds[1]],
   "original_max_triangle_edge_m":bounds[2],"native_base":native,
   "material_variants":variants})
 if len(rows)!=37 or len(payloads)<37:
  raise ValueError("Incomplete direct UE static material cook")
 return payloads,rows,reb
def main():
 import argparse,os,shutil
 ap=argparse.ArgumentParser(description=__doc__)
 ap.add_argument("--apply",action="store_true")
 args=ap.parse_args()
 payloads,rows,rebound=prepare()
 # Before mutation verify each reconstructed original material slot, topology
 # and reference. Refuse silently overwriting a separately edited base YDR.
 for relative,(data,refs,source) in sorted(payloads.items()):
  file=A/relative
  if not file.is_file():raise FileNotFoundError("Native UE YDR missing: "+str(file))
  if relative==rebound["models"][source]["native_mesh"]:
   expected=rebound["models"][source]["native_sha256"]
   if hashlib.sha256(file.read_bytes()).hexdigest()!=expected:
    raise ValueError("Original base YDR independently edited: "+str(file))
  tmp=file.with_name(file.stem+".northstar_source_check.ydr")
  try:
   if tmp.exists():raise FileExistsError("Existing QA file "+str(tmp))
   tmp.write_bytes(data)
   verify_parts(tmp,refs)
  finally:
   if tmp.exists():tmp.unlink()
 before={rel:hashlib.sha256((A/rel).read_bytes()).hexdigest()
         for rel in payloads}
 changed=sum(before[rel]!=hashlib.sha256(x[0]).hexdigest()for rel,x in payloads.items())
 if not args.apply:
  print(json.dumps({"preflight":"PASS","source_models":len(rows),
   "native_assets":len(payloads),"different_assets":changed,
   "source":"Unreal GeometryScript exact LOD0; dry run only"},indent=2))
  return
 BACKUP.mkdir(parents=True,exist_ok=True)
 for relative in sorted(payloads):
  orig=A/relative;backup=BACKUP/relative
  backup.parent.mkdir(parents=True,exist_ok=True)
  if backup.exists():
   if hashlib.sha256(backup.read_bytes()).hexdigest()!=before[relative]:
    raise FileExistsError("Previous backup does not match existing source")
  else:shutil.copy2(orig,backup)
 for relative,(data,refs,source) in sorted(payloads.items()):
  file=A/relative
  if before[relative]==hashlib.sha256(data).hexdigest():continue
  temp=file.with_name(file.name+".directue.tmp")
  try:
   if temp.exists():raise FileExistsError("Existing temporary YDR")
   temp.write_bytes(data)
   os.replace(temp,file)
   verify_parts(file,refs)
  finally:
   if temp.exists():temp.unlink()
 for row in rows:
  meta=rebound["models"][row["source"]]
  meta["native_sha256"]=hashlib.sha256((A/meta["native_mesh"]).read_bytes()).hexdigest()
  meta["lod0_parts"]=row["native_sections"]
  meta["source_geometry"]="Unreal GeometryScript LOD0 direct, no FBX2glTF"
  meta["direct_source_sha256"]=row["source_sha256"]
  meta["original_source_triangles"]=row["source_lod0_triangles"]
  meta["unresolved_parts"]=sum(
   ref.endswith("@unresolved")for ref in payloads[meta["native_mesh"]][1])
  meta["source_ymat_bindings"]=payloads[meta["native_mesh"]][1]
 (M/"rebound_static_materials.json").write_text(
   json.dumps(rebound,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
 native=M/"native_static_meshes.json"
 if native.exists():
  catalog=json.loads(native.read_text("utf8"))
  for row in rows:
   key=row["source"].removeprefix("/Game/")+".fbx"
   if key not in catalog["models"]:
    raise ValueError("Source FBX report key absent: "+key)
   item=catalog["models"][key]
   item["native_sha256"]=rebound["models"][row["source"]]["native_sha256"]
   item["native_geometry_source"]="Unreal GeometryScript LOD0 direct"
   item["direct_source_sha256"]=row["source_sha256"]
   item["triangles"]=row["source_lod0_triangles"]
  native.write_text(json.dumps(catalog,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
 output={"schema":"northstar.actionrpg.direct_static_geometry_cook.v1",
   "source_export_count":37,"native_assets":len(payloads),
   "repaired_assets":changed,
   "source_triangles":sum(x["source_lod0_triangles"]for x in rows),
   "source_provenance":"Original UE GeometryScript LOD0, read-only isolated workcopy",
   "original_model_backups":str(BACKUP),"models":rows}
 REPORT.write_text(json.dumps(output,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
 print(json.dumps({"status":"SOURCE_GEOMETRY_VERIFIED","source_static_meshes":37,
   "native_assets":len(payloads),"changed":changed,
   "source_triangles":output["source_triangles"],"report":str(REPORT)},indent=2))

if __name__=="__main__":main()



#!/usr/bin/env python3
"""Audit 12 source UE SkeletalMesh per-corner UV/normal/position streams in YDD."""
from pathlib import Path
import json,gzip,zlib,struct,hashlib,math,sys
from blake3 import blake3
ROOT=Path(__file__).resolve().parents[1]
P=ROOT.parent/"Projects"/"ActionRPG_NorthStar";M=P/"migration";A=P/"assets"
r=json.loads((M/"original_skinned_cook_report.json").read_text("utf8"))
source={}
for f in (M/"exports/skeletal_geometry").glob("*.json.gz"):
 doc=json.loads(gzip.decompress(f.read_bytes()))
 source[doc["source_asset"]]=doc
stats={"original_skeletal_models":len(r["meshes"]),
 "native_skeletal_meshes_verified":0,"original_triangle_corners_compared":0,
 "source_skinning_parts_verified":0,"native_uv_discrepancies":0,
 "native_normal_discrepancies":0,"native_position_discrepancies":0,
 "source_material_refs_verified":0}
issues=[]
def close(a,b):return math.isclose(float(a),float(b),abs_tol=2e-5,rel_tol=1e-6)
for item in r["meshes"]:
 doc=source[item["source"]];file=A/item["model"];blob=file.read_bytes()
 if hashlib.sha256(blob).hexdigest()!=item["cooked_sha256"]:
  issues.append("Source YDD changed: "+item["source"]);continue
 packed=struct.unpack_from("<Q",blob,16)[0]
 body=zlib.decompress(blob[-packed:],-15)
 if blake3(body).digest()!=blob[32:64]:
  issues.append("Source YDD decoded checksum mismatch: "+item["source"]);continue
 geo=struct.unpack_from("<Q",body,32)[0]
 parts,flags=struct.unpack_from("<II",body,geo)
 off=geo+72
 matref=[]
 for matid in range(parts):
  name,material,nv,ni,*_rest=struct.unpack_from("<4I6f2I",body,off)
  if nv<=0 or ni%3:issues.append("YDD invalid part size "+item["source"]);break
  vertex_start=off+48
  idx_start=vertex_start+80*nv
  native_indices=struct.unpack_from("<"+str(ni)+"I",body,idx_start)
  source_faces=[t for t in doc["triangles"] if t[1]==matid]
  if len(source_faces)*3!=ni:
   issues.append("YDD source triangle count mismatch "+item["source"]);break
  material_strings=body[120:geo]
  end=material_strings.find(b"\0",material)
  ref=material_strings[material:end].decode("utf8")
  matref.append(ref)
  if ref.startswith("materials/unreal_sources/") and (A/ref.split("@",1)[0]).is_file():
   stats["source_material_refs_verified"]+=1
  else:issues.append("YDD missing source material "+ref)
  for tri,t in enumerate(source_faces):
   indices,_,uvs,normals=t
   for corner,source_idx in enumerate(indices):
    native_index=native_indices[tri*3+corner]
    if native_index>=nv:issues.append("YDD vertex index out of range");continue
    attributes=struct.unpack_from("<8f",body,vertex_start+native_index*32)
    pos=doc["vertices"][source_idx][0]
    source_pos=(pos[0]/100,pos[2]/100,-pos[1]/100)
    normal=normals[corner]
    source_normal=(normal[0],normal[2],-normal[1])
    if not all(close(a,b)for a,b in zip(attributes[0:3],source_pos)):
     stats["native_position_discrepancies"]+=1
    if not all(close(a,b)for a,b in zip(attributes[3:6],source_normal)):
     stats["native_normal_discrepancies"]+=1
    if not all(close(a,b)for a,b in zip(attributes[6:8],uvs[corner])):
     stats["native_uv_discrepancies"]+=1
    stats["original_triangle_corners_compared"]+=1
  off=idx_start+ni*4
  stats["source_skinning_parts_verified"]+=1
 if off!=len(body):
  issues.append("YDD part decode does not cover full source "+item["source"])
 stats["native_skeletal_meshes_verified"]+=1
status={"schema":"northstar.actionrpg.source_skeletal_lod0_uv_audit.v1",**stats,
        "issues":issues,"source":"UE5.8 geometry skin original per-triangle corner UVs"}
(M/"SKELETAL_UV_FIDELITY.json").write_text(
 json.dumps(status,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
print(json.dumps(status,ensure_ascii=False,indent=2))
if issues or any(stats[x]for x in ("native_uv_discrepancies","native_normal_discrepancies","native_position_discrepancies")):sys.exit(1)

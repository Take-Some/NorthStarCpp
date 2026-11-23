#!/usr/bin/env python3
"""Repair incorrect non-interleaved source static YDR LOD0 vertex streams.

Uses original Unreal UE-exported GLB vertex/normal/UV/indices and existing
source-material/instance-override references. Back up all old YDR. No
source Unreal files are modified.
"""
from pathlib import Path
import json,hashlib,sys
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.cook_actionrpg_static_meshes import glb_geometry
from tools.rebind_actionrpg_materials import write_ydr,split_sections
from tools.dev.cp77_glb_parts_to_ydr import verify_parts
P=ROOT.parent/"Projects"/"ActionRPG_NorthStar";M=P/"migration";A=P/"assets"
def doc(name):return json.loads((M/name).read_text("utf8"))
static=doc("native_static_meshes.json")["models"]
report=doc("rebound_static_materials.json")
original=doc("native_source_materials.json")["materials"]
ref_by_source={m["unreal_material"]:m["native_reference"]for m in original}
results={}
backup_root=M/"backups_before_static_vertex_stride_repair"
for relative,record in sorted(static.items()):
 package="/Game/"+str(Path(relative).with_suffix("")).replace("\\","/")
 source=report["models"][package]
 glb=M/record["glb"]
 verts,indices,parts,_,_,_=glb_geometry(glb)
 sections=split_sections(verts,indices,parts)
 base=source["source_ymat_bindings"]
 mapping={source["native_mesh"]:base}
 for row in source.get("source_variations",[]):
  native=row["variant_native_mesh"]
  if native==source["native_mesh"]:continue
  overrides=row["source_materials"]
  materials=[ref_by_source[overrides[i]] if i<len(overrides) and
    overrides[i] in ref_by_source else base[i]
    for i in range(len(sections))]
  if native in mapping and mapping[native]!=materials:
   raise ValueError("Ambiguous material variant mapping "+native)
  mapping[native]=materials
 for relative_native,refs in mapping.items():
  dest=A/relative_native
  desired=write_ydr(Path(relative_native).stem,sections,refs)
  previous=dest.read_bytes()
  oldhash=hashlib.sha256(previous).hexdigest()
  newhash=hashlib.sha256(desired).hexdigest()
  if relative_native==source["native_mesh"] and oldhash!=source["native_sha256"] and oldhash!=newhash:
   raise ValueError("Native static mesh changed since original rebind: "+relative_native)
  if desired!=previous:
   backup=backup_root/relative_native
   backup.parent.mkdir(parents=True,exist_ok=True)
   if backup.exists() and backup.read_bytes()!=previous:
    raise ValueError("Native YDR altered after original backup: "+relative_native)
   if not backup.exists():backup.write_bytes(previous)
   tmp=dest.with_suffix(".ydr.generated_tmp")
   tmp.write_bytes(desired)
   tmp.replace(dest)
  verified=verify_parts(dest,refs)
  if verified["vertices"]!=len(verts) or verified["triangles"]!=len(indices)//3:
   raise ValueError("Source geometric parity failed: "+relative_native)
  results[relative_native]={"original_source":package,"vertices":verified["vertices"],
    "triangles":verified["triangles"],"sections":verified["parts"],
    "old_ytd_sha256":oldhash,"corrected_ytd_sha256":newhash,
    "changed":oldhash!=newhash}
  if relative_native==source["native_mesh"]:
   source["native_sha256"]=newhash
reportpath=M/"rebound_static_materials.json"
reportpath.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
out=M/"native_static_vertex_stride_repair.json"
out.write_text(json.dumps({"schema":"northstar.actionrpg.native_ydd_vertex_stride_repair.v1",
 "source":"original UE LOD0 FBX+GLB; P3 N3 UV2 interleaved with 48 reserved bytes per vertex",
 "models":results,"total_models":len(results),"changed_models":sum(v["changed"]for v in results.values())},
 ensure_ascii=False,indent=2)+"\n",encoding="utf8")
print("source YDR rebuilt:",len(results),"changed:",sum(v["changed"]for v in results.values()))

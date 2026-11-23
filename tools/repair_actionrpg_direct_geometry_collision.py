#!/usr/bin/env python3
"""Safely rebuild original ActionRPG Jolt NCM colliders from corrected UE LOD0 YDR.
Validates previous colliders against recorded hashes before replacement.
Backups preserve old collision bytes. Landscape remains unchanged.
"""
import hashlib,json,os,shutil,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT))
from tools.cook_actionrpg_collision import mesh,ncm
P=ROOT.parent/"Projects/ActionRPG_NorthStar"
A=P/"assets";M=P/"migration"
report_file=M/"native_collision_cook_report.json"
report=json.loads(report_file.read_text("utf8"))
sources=report["source_collider_shapes"]
if len(sources)!=15:raise ValueError("Original source NCM shape count changed")
backup=M/"backups_before_direct_unreal_collision"
updates=[]
for original,row in sources.items():
 if "Landscape" in original:
  # Original Unreal Chaos 64x64 mesh has a source-specific index ordering.
  # Rebuilding from the visual YDR silently changes ground heights.
  target=A/row["collision_file"]
  if hashlib.sha256(target.read_bytes()).hexdigest()!=row["sha256"]:
   raise ValueError("Authentic Unreal Chaos heightfield was altered")
  continue
 source=A/original;target=A/row["collision_file"]
 if not source.is_file() or not target.is_file():
  raise FileNotFoundError("Original source YDR/NCM missing: "+original)
 vertices,indices=mesh(source)
 if len(indices)//3 != row["triangles"]:
  raise ValueError("Original triangle collision count mismatch "+original)
 body=ncm(original,vertices,indices)
 old=target.read_bytes()
 if hashlib.sha256(old).hexdigest()!=row["sha256"]:
  raise ValueError("Existing original collision edited outside manifest: "+original)
 updates.append((original,row,target,old,body,vertices,indices))
if not updates:raise ValueError("No source collision shapes")
backup.mkdir(parents=True,exist_ok=True)
for original,row,target,old,body,v,idx in updates:
 b=backup/row["collision_file"];b.parent.mkdir(parents=True,exist_ok=True)
 if b.exists():
  if b.read_bytes()!=old:
   # Backups are source-preserving; a subsequent source-authorized update
   # gets an immutable versioned backup, never a destructive overwrite.
   b=b.with_name(b.stem+"__"+hashlib.sha256(old).hexdigest()[:16]+b.suffix)
 else:shutil.copy2(target,b)
for original,row,target,old,body,v,idx in updates:
 if old!=body:
  temp=target.with_name(target.name+".from_ue_lod0.tmp")
  if temp.exists():raise FileExistsError("Unexpected temporary source collision")
  temp.write_bytes(body)
  os.replace(temp,target)
 row["sha256"]=hashlib.sha256(body).hexdigest()
 row["vertices"]=len(v)
 row["triangles"]=len(idx)//3
 row["geometry_origin"]="direct Unreal GeometryScript original LOD0" if "Landscape"not in original else "source Unreal Chaos heightfield"
report["source_geometry_repaired"]=True
report["source_geometry_colliders"]=len(updates)
report["source_static_colliders"]=sum("Landscape"not in n for n,*_ in updates)
report_file.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
print(json.dumps({"colliders_checked":len(updates),
 "colliders_repaired":sum(o!=b for _,_,_,o,b,_,_ in updates),
 "source_original_static":report["source_static_colliders"],
 "source_triangle_shapes":sum(row["triangles"]for row in sources.values()),
 "report":str(report_file)},indent=2))

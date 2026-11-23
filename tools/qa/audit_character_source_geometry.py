#!/usr/bin/env python3
"""Read-only GLB source geometry, IBM and skin-weight fidelity gate.

Measures loss from mapping arbitrary RED4 joints to NorthStar's 71-joint rig.
Does not claim GPU parity or modify source/installed assets.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.build_native_female_character import read_glb,accessor
from tools.qa import build_female_urban_hd as hd

INVENTORY=ROOT/"out/qa/cp77_real_variants/source_inventory.json"
MAX_REMAP=.02

def inspect(path,native,world):
    doc,blob=read_glb(path)
    skin=doc["skins"][0]
    joints=skin["joints"]
    if "inverseBindMatrices" not in skin:
        raise ValueError("GLB lacks original inverse bind matrices")
    ibms=accessor(doc,blob,skin["inverseBindMatrices"])
    if len(ibms)!=len(joints):
        raise ValueError("Inverse bind matrix count differs from joint count")
    invalid=[]
    for i,m in enumerate(ibms):
        if len(m)!=16 or not all(math.isfinite(float(v)) for v in m):
            invalid.append(i)
            continue
        # glTF column-major affine 4x4. Reject invalid homogeneous row,
        # degenerate rotations/scales and non-finite translations.
        det=(m[0]*(m[5]*m[10]-m[9]*m[6])
            -m[4]*(m[1]*m[10]-m[9]*m[2])
            +m[8]*(m[1]*m[6]-m[5]*m[2]))
        if (abs(det)<1e-9 or max(abs(m[3]),abs(m[7]),abs(m[11]))>1e-4
            or abs(m[15]-1)>1e-4):
            invalid.append(i)
    roles=tuple("source_audit_"+str(i) for i in range(len(doc["meshes"])))
    meshes=hd.read_source_glb(path,roles,native,world)
    sections=[]
    for index,(original,converted) in enumerate(zip(doc["meshes"],meshes)):
        primitive=original["primitives"][0]
        attrs=primitive["attributes"]
        pos=accessor(doc,blob,attrs["POSITION"])
        nor=accessor(doc,blob,attrs["NORMAL"])
        uv=accessor(doc,blob,attrs["TEXCOORD_0"])
        idx=[int(v[0]) for v in accessor(doc,blob,primitive["indices"])]
        unchanged=(len(pos)==len(converted.vertices)
             and idx==converted.indices
             and all(tuple(a)==tuple(b[0]) and tuple(c)==tuple(b[1])
                     and tuple(d)==tuple(b[2])
                     for a,c,d,b in zip(pos,nor,uv,converted.vertices)))
        sections.append({"section":index,"sourceVertices":len(pos),
          "sourceTriangles":len(idx)//3,
          "geometryNormalsUV0Unchanged":unchanged,
          "sourceWeightsRemappedPerVertex":
            converted.notes["mapped_extra_weight_per_vertex"],
          "unmatchedSourceJoints":len(converted.notes["nonmatching_roots"])})
    is_hair=("hair" in path.name.lower() or path.name.lower().startswith("hh_")
             or "modern_bob" in path.name.lower())
    remap=max((s["sourceWeightsRemappedPerVertex"] for s in sections),default=0)
    blockers=[]
    if invalid:blockers.append("invalid_inverse_bind_matrices")
    if not all(s["geometryNormalsUV0Unchanged"] for s in sections):
        blockers.append("vertex_index_normal_or_uv_mismatch")
    if is_hair and remap>MAX_REMAP:
        blockers.append("hair_source_joints_remapped")
    return {"source":str(path),"sha256":hashlib.sha256(path.read_bytes()).hexdigest(),
      "jointCount":len(joints),"inverseBindMatricesChecked":len(ibms),
      "invalidInverseBindMatrices":invalid,"sections":sections,
      "hair":is_hair,"status":"PASS" if not blockers else "BLOCKED",
      "blockers":blockers,"gpuVisualVerified":False}

def run():
    inv=json.loads(INVENTORY.read_text("utf8"))["source_items"]
    _,native,world=hd.target_skeleton()
    files={"modern_bob":hd.VAR/"source/hair/modern_bob.glb"}
    for key in ("pixie_hair","corporate_hair","business_shirt",
                "business_jacket","casual_tee","workwear_shirt",
                "punk_torn","punk_bomber"):
        entries=inv.get(key,{}).get("glb",[])
        if len(entries)==1:
            files[key]=Path(entries[0]["path"])
    rows={}
    for name,path in files.items():
        try:
            rows[name]=inspect(path,native,world)
        except (OSError,ValueError,KeyError,IndexError,TypeError) as exc:
            rows[name]={"source":str(path),"status":"ERROR","reason":str(exc)}
    # RED4 hair card/cap material slots are distinct; a shared tint is not parity.
    deps_path=ROOT/"out/qa/cp77_real_variants/source_material_dependencies.json"
    if deps_path.is_file():
        dependencies=json.loads(deps_path.read_text("utf8"))["items"]
        for name,path in files.items():
            if not (name.endswith("hair") or name=="modern_bob"):
                continue
            item=dependencies.get(path.stem)
            if not item:
                rows[name]["sourceMaterialAudit"]="SOURCE_MATERIAL_METADATA_MISSING"
                continue
            slots=sorted({s.get("source_material","")
                         for s in item.get("sections",[]) if s.get("source_material")})
            rows[name]["originalMaterialSlots"]=slots
            rows[name]["sourceMaterialAudit"]=(
                "NEEDS_PER_SLOT_HAIR_SHADERS" if len(slots)>1
                else "NEEDS_ORIGINAL_HAIR_SHADER_VISUAL_VERIFICATION")
            if len(slots)>1 and rows[name]["status"]=="PASS":
                rows[name]["status"]="BLOCKED"
                rows[name].setdefault("blockers",[]).append("hair_material_sections_not_verified")
    return {"schema":"northstar.characters.source-fidelity.v1",
       "status":"PASS" if rows and all(x["status"]=="PASS" for x in rows.values())
                         else "BLOCKED","assets":rows}

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--output",type=Path,default=ROOT/"out/qa/character_source_geometry.json")
    args=parser.parse_args()
    r=run()
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(r,indent=2)+"\n","utf8")
    print(json.dumps({"status":r["status"],"assets":{
         k:{"status":v["status"],"joints":v.get("jointCount"),
            "invalidIBM":len(v.get("invalidInverseBindMatrices",[])),
            "blockers":v.get("blockers",[]),"reason":v.get("reason")}
         for k,v in r["assets"].items()}},indent=2))

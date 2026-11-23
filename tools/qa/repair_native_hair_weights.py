#!/usr/bin/env python3
"""Safely recook hair skin streams in existing YDD without changing other sections.

Uses existing author-authored native 71-joint fallback, retaining all geometry.
Not a replacement for source RED4 hair dynamics/extra strand joints.
"""
from __future__ import annotations
import argparse,hashlib,json,os,shutil,struct,zlib,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa import build_female_urban_hd as hd
from tools.qa.build_native_female_character import read_glb,pack_listfile
from tools.qa.audit_native_hair_cooking import sections,compare
OUT=ROOT/"out/qa"

def recook(variant,apply):
    manifest=hd.SHARED/"characters/humanoid/variants"/variant/"assembly.json"
    assembly=json.loads(manifest.read_text("utf8"))
    if assembly.get("sourceParts",{}).get("hair")!="pixie_hair":
        raise ValueError("Only source-backed pixie hair is authorized for repair")
    inventory=json.loads((OUT/"cp77_real_variants/source_inventory.json").read_text("utf8"))["source_items"]
    source=Path(inventory["pixie_hair"]["glb"][0]["path"])
    documented=inventory["pixie_hair"]["glb"][0]["sha256"]
    if hashlib.sha256(source.read_bytes()).hexdigest()!=documented:
        raise ValueError("Original hair source hash mismatch")
    doc,_=read_glb(source)
    _,native,world=hd.target_skeleton()
    roles=tuple("hair_pixie_"+str(i) for i in range(len(doc["meshes"])))
    expected=hd.read_source_glb(source,roles,native,world)
    target=hd.SHARED/assembly["runtimeModel"]
    original=target.read_bytes()
    compressed,length=struct.unpack_from("<QQ",original,16)
    raw=bytearray(zlib.decompress(original[-compressed:],-15))
    if len(raw)!=length:raise ValueError("Original native YDD length mismatch")
    found=sections(target)
    mismatches={}
    for part in expected:
        if part.name not in found:raise ValueError("Missing cooked section "+part.name)
        row=compare(found[part.name],part)
        mismatches[part.name]=row.get("skinWeightMismatches",0)
        if row.get("geometryUVNormalMismatches",0) or row.get("reason"):
            raise ValueError("Native geometry differs; refusing skin-only repair")
        _,start,nv,ni=found[part.name]
        stream=start+nv*32
        for i,(_,_,_,joints,weights) in enumerate(part.vertices):
            struct.pack_into("<4H4f4H4f",raw,stream+i*48,
                *joints[:4],*weights[:4],*joints[4:],*weights[4:])
    newer=pack_listfile(2,bytes(raw),assembly["runtimeModel"],"ydd_skeletal")
    stage=OUT/"hair_repair_stage"
    stage.mkdir(parents=True,exist_ok=True)
    candidate=stage/(variant+".ydd")
    candidate.write_bytes(newer)
    cooked=sections(candidate)
    if not all(compare(cooked[x.name],x)["pass"] for x in expected):
        raise ValueError("Repaired native model differs from expected source mapping")
    oldsha=hashlib.sha256(original).hexdigest()
    newsha=hashlib.sha256(newer).hexdigest()
    if apply and oldsha!=newsha:
        backups=OUT/"hair_repair_backups"
        backups.mkdir(parents=True,exist_ok=True)
        backup=backups/(variant+"-"+oldsha[:16]+".ydd")
        if not backup.exists():shutil.copy2(target,backup)
        temp=target.with_name(target.name+".hair_repair_pending")
        try:
            temp.write_bytes(newer)
            if hashlib.sha256(temp.read_bytes()).hexdigest()!=newsha:
                raise ValueError("Written skin stream hash mismatch")
            os.replace(temp,target)
        finally:
            temp.unlink(missing_ok=True)
    return {"variant":variant,"applied":bool(apply and oldsha!=newsha),
        "previousSHA256":oldsha,"candidateSHA256":newsha,
        "initialSkinMismatches":mismatches,"sourceHashVerified":True,
        "newNativeSkinVerified":True,
        "originalExtraHairJointsPreserved":False,
        "gpuVisualVerified":False}

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    rows=[]
    for name in ("female_casual_02","female_punk_01"):
        rows.append(recook(name,args.apply))
    result={"schema":"northstar.characters.hair-retarget-repair.v1",
       "result":rows,"gpuVisualVerified":False}
    out=OUT/"native_hair_repair_report.json"
    out.write_text(json.dumps(result,indent=2)+"\n","utf8")
    print(json.dumps(result,indent=2))
if __name__=="__main__":main()

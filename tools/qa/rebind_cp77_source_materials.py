#!/usr/bin/env python3
"""Rebind original YDR submesh sections to verified source RED4 YMAT materials.

Only changes material references when a source path and authored source slot
resolve to the newly packaged original material. The original GLB geometry,
vertex and triangle counts, all scene entity transforms remain unchanged.
Original assets are preserved in SHA-addressed backups.
"""
from __future__ import annotations
import argparse, hashlib, json, os, shutil, sys
from pathlib import Path
import xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
OUT=ROOT/"out/qa/cp77_material_rebind"

def hash_file(path:Path)->str:
    h=hashlib.sha256()
    with open(path,"rb") as f:
        for chunk in iter(lambda:f.read(1024*1024),b""):h.update(chunk)
    return h.hexdigest()

def perform(apply:bool)->dict:
    sys.path.insert(0,str(ROOT))
    import tools.create_cp77_official_benchmark as official
    from tools.dev.cp77_glb_parts_to_ydr import (
        write_parts,source_section_index)
    from tools.dev.verify_cp77_benchmark_materials import verify_materials
    official.configure()
    manifest_file=official.REPORT
    manifest=json.loads(manifest_file.read_text(encoding="utf-8"))
    bindings=json.loads((PROJECT/"cp77_additional_material_manifest.json").read_text(
        encoding="utf-8"))["bindings"]
    library=ET.parse(PROJECT/"assets/materials/cp77_official.ymat.xml")
    materials={m.attrib["name"] for m in library.getroot().findall("Material")}
    staged=[]
    candidates=[]
    count=0
    old_bytes=manifest_file.read_bytes()
    for ref,asset in manifest["assets"].items():
        old=asset["original_sections"]
        desired=[part["material"] for part in old]
        slots=asset.get("source_material_slots",[])
        indexes=[]
        for i,part in enumerate(old):
            ordinal=source_section_index(part["mesh_name"],i)
            slot=slots[ordinal] if ordinal<len(slots) else ""
            match=bindings.get(ref+"|"+slot)
            if not match:continue
            if match["material"] not in materials:
                raise RuntimeError("Native YMAT material is missing: "+match["material"])
            new="materials/cp77_official.ymat@"+match["material"]
            if desired[i]!=new:
                desired[i]=new
                indexes.append(i)
        if not indexes:continue
        glb=official.resource_export_path(ref)
        target=PROJECT/"assets"/asset["asset_path"]
        if not glb.is_file() or not target.is_file():
            raise FileNotFoundError(f"Missing original source or YDR: {glb}, {target}")
        candidates.append((ref,target,glb,desired,indexes))
        count+=len(indexes)
    report={"status":"dry-run" if not apply else "staging",
            "models_with_binding_changes":len(candidates),
            "changed_sections":count,
            "all_source_models":len(manifest["assets"])}
    if not apply:return report
    stage=OUT/"stage"
    backup=OUT/"backup"
    stage.mkdir(parents=True,exist_ok=True)
    backup.mkdir(parents=True,exist_ok=True)
    for ref,target,glb,desired,indexes in candidates:
        current=manifest["assets"][ref]
        temp=stage/target.name
        metadata=write_parts(glb,temp,lambda i,name,material:desired[i])
        if any(metadata[k]!=current[k] for k in ("parts","vertices","triangles")):
            raise RuntimeError("YDR geometry topology changed: "+ref)
        original=current["original_sections"]
        new=metadata["original_sections"]
        if len(original)!=len(new) or any(
                (a["name"],a["mesh_name"],a["triangles"])!=
                (b["name"],b["mesh_name"],b["triangles"])
                for a,b in zip(original,new)):
            raise RuntimeError("Native mesh section identity changed: "+ref)
        if metadata.get("source_glb_sha256")!=current.get("source_glb_sha256"):
            raise RuntimeError("Source GLB changed since original import: "+ref)
        staged.append((ref,target,temp,metadata))
    updated=json.loads(old_bytes)
    for ref,_,_,metadata in staged:
        updated["assets"][ref]={**updated["assets"][ref],**metadata}
    new_manifest=(json.dumps(updated,ensure_ascii=False,indent=2)+"\n").encode("utf8")
    old_manifest_backup=backup/("official_benchmark_"+hashlib.sha256(old_bytes).hexdigest()[:16]+".json")
    if not old_manifest_backup.exists():old_manifest_backup.write_bytes(old_bytes)
    staging_manifest=stage/"official_benchmark_manifest.json"
    staging_manifest.write_bytes(new_manifest)
    old_hashes={}
    done=[]
    try:
        for ref,target,temp,metadata in staged:
            digest=hash_file(target)
            original=backup/(target.stem+"_"+digest[:12]+target.suffix)
            if not original.exists():shutil.copy2(target,original)
            old_hashes[target]=original
            os.replace(temp,target)
            done.append(target)
        os.replace(staging_manifest,manifest_file)
        qa=verify_materials(PROJECT,updated)
        if not qa.get("references_valid"):
            raise RuntimeError("YMAT/YTD provenance verification failed")
    except Exception:
        manifest_file.write_bytes(old_bytes)
        for target in reversed(done):
            shutil.copy2(old_hashes[target],target)
        raise
    report.update({"status":"applied","verified":True,
                   "sections_with_texture_maps":qa["sections"]-
                       qa["sections_without_texture_maps"],
                   "source_multilayer_sections":qa["sections_with_native_multilayer"],
                   "fallback_sections":qa["sections_with_shared_fallback_material"],
                   "sections_missing_textures":qa["sections_without_texture_maps"],
                   "previous_manifest":str(old_manifest_backup)})
    (OUT/"last_report.json").write_text(
        json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    return report

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    print(json.dumps(perform(args.apply),ensure_ascii=False,indent=2))

"""Apply verified RED4 mask-surplus YMAT bindings to the existing YDR mesh sections.

Original GLB geometry is re-packed without changing scene placement, topology,
or source LOD; original private files are backed up under out/qa.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import os
import shutil
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects"/"CyberpunkRendererBenchmark"
OUT=ROOT/"out"/"qa"/"cyberpunk_material_repair"

def sha(path:Path)->str:
    return hashlib.sha256(path.read_bytes()).hexdigest()

def run(apply:bool)->dict:
    sys.path.insert(0,str(ROOT))
    import tools.create_cp77_official_benchmark as official
    from tools.dev.cp77_glb_parts_to_ydr import write_parts
    official.configure()
    official.extended_bindings.cache_clear()
    manifest_path=PROJECT/"official_benchmark_manifest.json"
    source=json.loads(manifest_path.read_text(encoding="utf-8"))
    report=json.loads((PROJECT/"cp77_full_multilayer_binding_manifest.json").read_text(encoding="utf-8"))
    keys=set(report.get("source_masks_with_unused_extra_layers",{}))
    bindings=official.extended_bindings()
    xml=ET.parse(PROJECT/"assets"/"materials"/"cp77_official.ymat.xml")
    material_names={m.attrib["name"] for m in xml.getroot().findall("Material")}
    meshes=sorted({k.rsplit("|",1)[0] for k in keys})
    for key in keys:
        if key not in bindings or bindings[key]["material"] not in material_names:
            raise RuntimeError("Missing native YMAT binding: "+key)
    if not meshes:
        return {"status":"unchanged","meshes":0,"slots":0}
    pending=[]
    staged=OUT/"staged"
    backup=OUT/"backup"
    for ref in meshes:
        item=source["assets"].get(ref)
        if not item:
            raise RuntimeError("Original scene has no mesh: "+ref)
        target=PROJECT/"assets"/item["asset_path"]
        glb=official.resource_export_path(ref)
        if not glb.exists() or not target.exists():
            raise FileNotFoundError(str(glb)+" / "+str(target))
        target_stage=staged/target.name
        metadata=write_parts(glb,target_stage,
            lambda i,mesh_name,gltf_material:
                official.section_material(ref,i,mesh_name,gltf_material))
        prev=item["original_sections"]
        new=metadata["original_sections"]
        if len(prev)!=len(new) or metadata["parts"]!=item["parts"] or (
            metadata["vertices"]!=item["vertices"] or
            metadata["triangles"]!=item["triangles"]
        ) or any(
            (a["name"],a["mesh_name"],a["triangles"]) !=
            (b["name"],b["mesh_name"],b["triangles"])
            for a,b in zip(prev,new)
        ):
            raise RuntimeError("Geometry topology changed, refusing: "+ref)
        changed=[i for i,(a,b) in enumerate(zip(prev,new))
                 if a["material"]!=b["material"]]
        if not changed:
            target_stage.unlink()
            continue
        for i in changed:
            ordinal=official.source_section_index(new[i]["mesh_name"],i)
            slots=item.get("source_material_slots",[])
            name=slots[ordinal] if ordinal<len(slots) else ""
            key=ref+"|"+name
            if key not in bindings or new[i]["material"]!=(
                    "materials/cp77_official.ymat@"+bindings[key]["material"]):
                raise RuntimeError("Unexpected unrelated material remap: "+key)
        pending.append((ref,item,target,target_stage,metadata,changed))
    plan={"status":"dry-run" if not apply else "applied",
          "mesh_candidates":len(meshes),"changed_meshes":len(pending),
          "changed_sections":sum(len(x[-1]) for x in pending),
          "source_slots":len(keys)}
    if not apply:return plan
    backup.mkdir(parents=True,exist_ok=True)
    original_manifest=backup/"official_benchmark_manifest.json"
    if not original_manifest.exists():
        shutil.copy2(manifest_path,original_manifest)
    completed=[]
    try:
        for ref,item,target,stage,metadata,changed in pending:
            original=backup/target.name
            if not original.exists():
                shutil.copy2(target,original)
            if sha(target)!=sha(original):
                raise RuntimeError("Target differs from archived baseline: "+ref)
            os.replace(stage,target)
            completed.append((target,original))
            source["assets"][ref]={**item,**metadata}
        temp=manifest_path.with_suffix(".pending.json")
        temp.write_text(json.dumps(source,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
        os.replace(temp,manifest_path)
    except Exception:
        for target,original in reversed(completed):
            shutil.copy2(original,target)
        shutil.copy2(original_manifest,manifest_path)
        raise
    OUT.mkdir(parents=True,exist_ok=True)
    (OUT/"result.json").write_text(json.dumps(plan,indent=2)+"\n",encoding="utf-8")
    return plan

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    print(json.dumps(run(args.apply),ensure_ascii=False,indent=2))

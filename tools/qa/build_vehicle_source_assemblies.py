#!/usr/bin/env python3
"""Inventory every locally imported RED4 vehicle part without inventing components."""
from __future__ import annotations
import hashlib,json,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.restore_supron_materials import meta as read_nvrm_metadata
ASSETS=ROOT.parent/"Projects/VehicleSystemsTest/assets"
VEHICLES=("mahir_mt28","mahir_supron")
CATEGORIES=("interaction_collider","shadow","wheel","tire","door","window",
            "headlight","position_lights","body_lights","wipers","chassis",
            "interior","int_seats","luggage","bumper","hood","trunk","step",
            "body","other")
def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()
def category(name):
    low=name.lower()
    for c in CATEGORIES[:-1]:
        if c in low:return c
    return "other"
def build(name):
    base=ASSETS/"models"/name
    mats=ASSETS/"materials"/name
    if not base.is_dir():raise FileNotFoundError(base)
    components=[]
    for mesh in sorted(base.glob("*.ydr")):
        if mesh.read_bytes()[:4]!=b"NEF8":raise ValueError("Invalid native vehicle YDR: "+str(mesh))
        material=mats/(mesh.stem+".ymat")
        if material.exists() and material.read_bytes()[:4]!=b"NEF8":
            raise ValueError("Invalid native vehicle material: "+str(material))
        source_info={}
        if name=="mahir_supron":
            source=read_nvrm_metadata(mesh)
            source_info={"importedLocalBounds":source.get("bounds"),
               "sourceCoordinateConvention":source.get("import",{}).get("coordinates"),
               "sourceMaterialSlots":[v.get("name") for v in source.get("material_slots",[])],
               "sourcePartTransform":None,"nativeSubmeshCount":len(source.get("meshes",[]))}
        components.append({"id":mesh.stem,
            **source_info,
            "role":category(mesh.stem),
            "model":"models/"+name+"/"+mesh.name,
            "modelSHA256":sha(mesh),
            "material":"materials/"+name+"/"+material.name if material.exists() else None,
            "materialSHA256":sha(material) if material.exists() else None,
            "sourcePartTransformVerified":False,
            "originalMaterialShaderVerified":False})
    # Preserve original RED4 rig provenance without pretending that model
    # subassemblies are already attached in original runtime pose.
    rigfile=ASSETS/"vehicles"/(name+".red4-rig.json")
    red4_binding=None
    if rigfile.is_file():
        source=json.loads(rigfile.read_text("utf8"))
        expected=name.removeprefix("mahir_")
        if source.get("vehicle")!=expected:
            raise ValueError("Original vehicle rig binding identity mismatch")
        red4_binding={
            "asset":"vehicles/"+rigfile.name,
            "assetSHA256":sha(rigfile),
            "originalRigDepotPath":source["originalSourceDepotPath"],
            "originalRigSHA256":source["originalRigSHA256"],
            "boneCount":source["boneCount"],
            "doorJointCount":sum(len(x) for x in source["doorChainPaletteIndices"]),
            "originalComponentCount":len(source["sourceEntityComponents"]),
            "originalParentHierarchyPreserved":True,
            "originalPartTransformsAppliedToRuntime":False,
            "originalDoorAnimationsPlaying":False}
    result={"schema":"northstar.vehicle.source-assembly.v1",
        "originalRED4RigBinding":red4_binding,
        "vehicle":name,"sourceGame":"Cyberpunk 2077",
        "nativeComponents":len(components),
        "sourceMeshProvenanceVerified":False,
        "originalTransformsVerified":False,
        "originalDrivingModelVerified":False,
        "runtimeCompoundAssemblyImplemented":False,
        "gpuVisualVerified":False,
        "missingMaterialComponentCount":sum(x["material"] is None and
                         x["role"] not in ("shadow","interaction_collider")
                         for x in components),
        "parts":components}
    output=ASSETS/"vehicles"/(name+".source-assembly.json")
    output.write_text(json.dumps(result,indent=2,ensure_ascii=False)+"\n","utf8")
    return {"vehicle":name,"parts":len(components),
            "missingMaterials":result["missingMaterialComponentCount"],
            "manifest":str(output)}
if __name__=="__main__":
    built=[build(n) for n in VEHICLES]
    # Reapply source-provenance binding after a generated manifest refresh.
    # This does not apply unknown transforms to the runtime scene.
    if (ROOT/"out/qa/vehicle_red4_original/extraction_report.json").is_file():
        from tools.qa.resolve_red4_vehicle_component_transforms import run as bind_original
        bind_original(apply=True)
    print(json.dumps(built,indent=2))

"""Fail-closed audit of source-backed Cyberpunk 2077 vehicle imports."""
import argparse,hashlib,json,math,sys
from pathlib import Path
from xml.etree import ElementTree as ET
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
ASSETS=ROOT.parent/"Projects/VehicleSystemsTest/assets"
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
def audit_rig(path):
    info={"source":str(path),"blockers":[]}
    try:
        doc=ET.parse(path).getroot()
        if doc.tag!="NorthStarVehicleRig" or doc.get("version")!="4":
            raise ValueError("Unexpected .nvehicle schema")
        wheels=doc.findall("Wheel"); seats=doc.findall("Seat"); doors=doc.findall("Door")
        info.update(wheels=len(wheels),seats=len(seats),doors=len(doors))
        if not 2<=len(wheels)<=16: info["blockers"].append("invalid_wheel_count")
        if sum(s.get("role")=="1" for s in seats)!=1:
            info["blockers"].append("invalid_driver_seat")
        if not any(float(w.get("steer","0"))>0 for w in wheels):
            info["blockers"].append("no_steering")
        if not any(float(w.get("drive","0"))>0 for w in wheels):
            info["blockers"].append("no_drive")
        mounts=[]
        for w in wheels:
            mount=tuple(float(w.attrib[k]) for k in ("x","y","z"))
            radius=float(w.attrib["radius"])
            if not all(map(math.isfinite,mount)) or not math.isfinite(radius) or radius<=0:
                info["blockers"].append("invalid_wheel_geometry")
            mounts.append(mount)
        if len(set(mounts))!=len(mounts):
            info["blockers"].append("duplicate_wheel_mounts")
        info["visuals"]={}
        visual=doc.find("Visual")
        for key in ("mesh","wheel_mesh"):
            ref=visual.get(key) if visual is not None else None
            if ref:
                if ".." in ref or not ref.startswith("models/") or not ref.endswith(".ydr"):
                    info["blockers"].append("unsafe_"+key)
                else:
                    target=ASSETS/ref if (ASSETS/ref).is_file() else SHARED/ref
                    ok=target.is_file()
                    info["visuals"][key]={"ref":ref,"present":ok}
                    if not ok: info["blockers"].append("missing_"+key)
            elif key=="mesh":info["blockers"].append("no_native_visual")
        info["sourceGroup"]=(visual.get("mesh").split("/")[1]
            if visual is not None and visual.get("mesh","").startswith("models/")
            else "test_fixture")
        info["experimentalPhysics"]=True
        if not doc.findall("Powertrain"):
            info["blockers"].append("no_source_powertrain")
        if any(w.get("visual","").startswith("QA ") for w in wheels):
            info.setdefault("warnings",[]).append("qa_authored_wheel_scene_names")
        if doors and any(d.get("visual","").startswith("QA ") for d in doors):
            info.setdefault("warnings",[]).append("qa_authored_door_scene_names")
    except (ET.ParseError,KeyError,ValueError,OSError) as e:
        info["blockers"].append("invalid_rig:"+str(e))
    return info
def group(name):
    base=ASSETS/"models"/name
    mats=ASSETS/"materials"/name
    models=sorted(base.glob("*.ydr"))
    materials=sorted(mats.glob("*.ymat"))
    faulty=[p.name for p in models if p.stat().st_size<64 or p.read_bytes()[:4]!=b"NEF8"]
    unmatched=[p.name for p in models if not any(k in p.stem for k in ("_shadow","collider"))
               and not (mats/(p.stem+".ymat")).exists()]
    counts={s:sum(s in f.stem for f in models) for s in ("body","chassis","tire","wheel")}
    manifest=ASSETS/"vehicles"/(name+".source-assembly.json")
    assembly_verified=False
    source_rig_binding_verified=False
    if manifest.is_file():
        data=json.loads(manifest.read_text("utf8"))
        ids=[x["id"] for x in data.get("parts",[])]
        binding=data.get("originalRED4RigBinding")
        if binding:
            original_rig=ASSETS/binding["asset"]
            source_rig_binding_verified=(original_rig.is_file() and
               hashlib.sha256(original_rig.read_bytes()).hexdigest()==binding["assetSHA256"])
        assembly_verified=(data.get("vehicle")==name and
            len(ids)==len(set(ids)) and
            set(ids)=={x.stem for x in models})
        if assembly_verified:
            for part in data["parts"]:
                model=ASSETS/part["model"]
                material=ASSETS/part["material"] if part.get("material") else None
                if not (model.is_file() and hashlib.sha256(model.read_bytes()).hexdigest()==part["modelSHA256"]):
                    assembly_verified=False
                    break
                if material is not None and not (material.is_file() and hashlib.sha256(material.read_bytes()).hexdigest()==part["materialSHA256"]):
                    assembly_verified=False
                    break
    fingerprints={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in models}
    texroot=ASSETS/"textures"
    textures=[x for x in texroot.rglob("*.ytd") if name in x.parts]
    textures=sorted(textures)
    badtextures=[x.name for x in textures if x.stat().st_size<64 or x.read_bytes()[:4]!=b"NEF8"]
    return {"sourceRigBindingVerified":source_rig_binding_verified,
            "assemblyManifestPresent":manifest.is_file(),
            "assemblyHashesVerified":assembly_verified,
            "nativeTextureDictionaries":len(textures),
            "invalidTextureDictionaries":badtextures,
            "convertedTextureSHA256":{x.relative_to(texroot).as_posix():hashlib.sha256(x.read_bytes()).hexdigest()
                                     for x in textures},
            "convertedSHA256":fingerprints,
            "nativeModels":len(models),"nativeMaterials":len(materials),
            "categories":counts,"invalidNEF8":faulty,
            "unmatchedMaterialNames":unmatched,
            "sourceHandlingVerified":False,
            "sourceFileHashesVerified":False,
            "gpuVisualVerified":False}
def run():
    rigs={p.stem:audit_rig(p) for p in sorted((ASSETS/"vehicles").glob("*.nvehicle"))}
    sources={name:group(name) for name in ("mahir_mt28","mahir_supron")}
    from tools.qa.audit_vehicle_scene_bindings import run as scene_binding_audit
    from tools.qa.audit_mt28_source_rig import run as source_rig_audit
    from tools.qa.audit_red4_vehicle_rig_parity import run as original_red4_audit
    from tools.qa.audit_red4_vehicle_physics_sources import run as original_physics_audit
    red4=original_red4_audit()
    physics_provenance=original_physics_audit()
    scene=scene_binding_audit()
    mt28_source_rig=source_rig_audit()
    blockers=[]
    if red4["status"]!="PASS":
        blockers.append("original_red4_vehicle_rig_parity_blocked")
    if not scene["allCurrentNamedBindingsValid"]:
        blockers.append("runtime_vehicle_scene_binding_invalid")
    if not mt28_source_rig["wheelXZMatchesSource"]:
        blockers.append("mt28_source_wheel_xz_mismatch")
    if not mt28_source_rig["wheelbaseMatchesSource"]:
        blockers.append("mt28_source_wheelbase_mismatch")
    for n,g in sources.items():
        if not g["nativeModels"] or g["invalidNEF8"]:blockers.append(n+":geometry")
        if not g["assemblyHashesVerified"]:blockers.append(n+":source_assembly_invalid")
        if not g["sourceRigBindingVerified"]:blockers.append(n+":source_rig_binding_invalid")
        if not g["nativeMaterials"]:blockers.append(n+":no_materials")
        if g["unmatchedMaterialNames"]:blockers.append(n+":material_slots")
        if any(c==0 for c in g["categories"].values()):blockers.append(n+":incomplete_parts")
    if "lab_mt28" not in rigs:blockers.append("mahir_mt28:no_vehicle_rig")
    if not any(v.get("sourceGroup")=="mahir_supron" for v in rigs.values()):
        blockers.append("mahir_supron:no_vehicle_rig")
    for k,v in rigs.items():
        if v["blockers"]:blockers.append(k+":rig_blocked")
    blockers.extend(("original_handling_parity_unverified",
                     "source_animations_and_damage_unverified",
                     "matched_gpu_reference_frames_missing"))
    return {"schema":"northstar.vehicle.port-fidelity.v1","status":"BLOCKED" if blockers else "PASS",
            "sourceGame":"Cyberpunk 2077","vehicles":rigs,"sourceModels":sources,
            "sceneBindings":scene,"mt28SourceRig":mt28_source_rig,
            "originalRED4Rig":red4,
            "originalPhysicsSourceProvenance":physics_provenance,
            "blockers":sorted(set(blockers))}
if __name__=="__main__":
    ap=argparse.ArgumentParser()
    ap.add_argument("--strict",action="store_true")
    ap.add_argument("--output",type=Path,default=ROOT/"out/qa/vehicle_port_fidelity.json")
    args=ap.parse_args()
    report=run()
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(report,indent=2,ensure_ascii=False)+"\n","utf8")
    print(json.dumps({"status":report["status"],"blockers":report["blockers"],
          "sources":{k:{"models":v["nativeModels"],"materials":v["nativeMaterials"],
          "unmatched":len(v["unmatchedMaterialNames"])}
          for k,v in report["sourceModels"].items()},
          "rigs":{k:v["blockers"] for k,v in report["vehicles"].items()}},indent=2))
    if args.strict and report["status"]!="PASS":sys.exit(2)

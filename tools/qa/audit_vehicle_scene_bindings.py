#!/usr/bin/env python3
"""Validate .nvehicle -> actual NEF8 scene entities and imported model bindings.

Structural QA only. Native physics tests must still validate motion, and
no original RED4 transform/handling parity is implied by matching names.
"""
from __future__ import annotations
import json,re,struct,sys,xml.etree.ElementTree as ET
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.dev.scene_binary import read_nef8_scene_records
PROJECT=ROOT.parent/"Projects/VehicleSystemsTest"
ASSETS=PROJECT/"assets"
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
SCENE=PROJECT/"main.nscn"
RE_MODEL=re.compile(rb"models/[a-zA-Z0-9_./-]+\.ydr")
RIGS=("lab_mt28","lab_car","scout_01")

def scene_entities():
    records=read_nef8_scene_records(SCENE.read_bytes())
    entries={}
    for kind,uid,blob in records:
        if kind!=2:continue
        if len(blob)<2:raise ValueError("Truncated entity record")
        n=struct.unpack_from("<H",blob)[0]
        if not n or n+2>len(blob):raise ValueError("Malformed entity name")
        name=blob[2:2+n].decode("utf8")
        refs=sorted(set(m.decode("ascii") for m in RE_MODEL.findall(blob)))
        if name in entries:
            entries[name]["ambiguous"]=True
        else:
            entries[name]={"entityId":uid,"models":refs,"ambiguous":False}
    return entries

def inspect(name,entities):
    p=ASSETS/"vehicles"/(name+".nvehicle")
    root=ET.parse(p).getroot()
    visual=root.find("Visual")
    source=visual.attrib.get("mesh","") if visual is not None else ""
    group=source.split("/")[1] if source.startswith("models/") else "test_fixture"
    parts={"rig":name,"sourceGroup":group,"wheels":[],"doors":[],
           "modelSceneBindings":[],"missingModels":[],"missingNodes":[],
           "allExistingBindingsValid":False,"originalSourceTransformsVerified":False}
    for tag,destination in (("Wheel","wheels"),("Door","doors")):
        for index,node in enumerate(root.findall(tag)):
            ref=node.attrib.get("visual","")
            entry=entities.get(ref)
            if not ref or entry is None:
                parts["missingNodes"].append(f"{tag}[{index}]:{ref}")
            else:
                if entry.get("ambiguous"):
                    parts["missingNodes"].append(f"Ambiguous {tag}[{index}]:{ref}")
                for model in entry["models"]:
                    if not ((ASSETS/model).is_file() or (SHARED/model).is_file()):
                        parts["missingModels"].append(model)
            parts[destination].append({"index":index,"node":ref,
                  "exists":entry is not None,
                  "models":entry["models"] if entry else []})
    model_entries=[(n,e["entityId"]) for n,e in entities.items() if source in e["models"]] if source else []
    parts["modelSceneBindings"]=[{"node":n,"entityId":uid} for n,uid in model_entries]
    if source and not model_entries:parts["missingNodes"].append("Visual.mesh:"+source)
    if source and not ((ASSETS/source).is_file() or (SHARED/source).is_file()):
        parts["missingModels"].append(source)
    parts["allExistingBindingsValid"]=not parts["missingNodes"] and not parts["missingModels"]
    visible=set(v for e in entities.values() for v in e["models"] if v.startswith("models/"+group+"/"))
    assembly=ASSETS/"vehicles"/(group+".source-assembly.json")
    if assembly.is_file():
        d=json.loads(assembly.read_text("utf8"))
        present=[p["id"] for p in d["parts"] if p["model"] in visible]
        missing=[p["id"] for p in d["parts"] if p["model"] not in visible
                 and p.get("role") not in ("shadow","interaction_collider")]
        parts["visibleSourcePartsInScene"]=present
        parts["sourcePartsNotVisibleInScene"]=missing
    return parts

def run():
    entities=scene_entities()
    rigs={name:inspect(name,entities) for name in RIGS}
    return {"schema":"northstar.vehicle.scene-binding-qa.v1",
      "scene":str(SCENE),"sceneEntityCount":len(entities),
      "rigs":rigs,"allCurrentNamedBindingsValid":all(r["allExistingBindingsValid"] for r in rigs.values()),
      "originalRED4AssemblyVerified":False,
      "GPUVisualVerified":False}

if __name__=="__main__":
    result=run()
    dest=ROOT/"out/qa/vehicle_scene_bindings.json"
    dest.parent.mkdir(parents=True,exist_ok=True)
    dest.write_text(json.dumps(result,indent=2)+"\n","utf8")
    summary={key:{"bound":v["allExistingBindingsValid"],
       "wheels":len(v["wheels"]),"doors":len(v["doors"]),
       "missingNodes":v["missingNodes"],
       "visibleSourceParts":len(v.get("visibleSourcePartsInScene",[])),
       "missingVisibleParts":len(v.get("sourcePartsNotVisibleInScene",[]))}
       for key,v in result["rigs"].items()}
    print(json.dumps({"entities":result["sceneEntityCount"],
       "allCurrentNamedBindingsValid":result["allCurrentNamedBindingsValid"],
       "rigs":summary},indent=2))

#!/usr/bin/env python3
"""Bind imported YDR part IDs to authoritative RED4 .ent component transforms.

Mesh name equality only. Preserve raw RED4 WorldTransform/parentTransform,
never infer missing parents, pivot scale, or claim runtime assembly parity.
"""
from __future__ import annotations
import argparse,collections,hashlib,json,os
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
ASSETS=ROOT.parent/"Projects/VehicleSystemsTest/assets"
ORIGINAL=ROOT/"out/qa/vehicle_red4_original/extraction_report.json"
REPORT=ROOT/"out/qa/red4_vehicle_component_transform_audit.json"
KEYS={
 "mahir_mt28":("mt28_root","mt28_body","mt28_doors","mt28_slots","mt28_wheel"),
 "mahir_supron":("supron_root","supron_body","supron_door_fl","supron_door_fr","supron_wheel"),
}
def digest(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def index_components(inventory,keys):
    by_mesh=collections.defaultdict(list)
    for key in keys:
        source=inventory[key]
        decoded=Path(source["json"])
        if not decoded.is_file() or not Path(source["raw"]).is_file():
            raise FileNotFoundError("Original RED4 file missing for "+key)
        if digest(Path(source["raw"]))!=source["sha256"]:
            raise ValueError("Original RED4 binary modified for "+key)
        root=json.loads(decoded.read_text("utf8"))["Data"]["RootChunk"]
        if root.get("$type")!="entEntityTemplate":
            raise ValueError("Unexpected original entity type")
        for ordinal,comp in enumerate(root["components"]):
            path=comp.get("mesh",{}).get("DepotPath",{}).get("$value")
            if not isinstance(path,str) or not path.lower().endswith(".mesh"):
                continue
            filename=path.replace("\\","/").rsplit("/",1)[-1].lower()
            item={"sourceKey":key,"componentIndex":ordinal,
                 "originalMeshDepotPath":path,
                 "originalEntityDepotPath":source["depotPath"],
                 "originalEntitySHA256":source["sha256"],
                 "name":comp.get("name",{}).get("$value"),
                 "componentType":comp["$type"],
                 "rawLocalTransform":comp.get("localTransform"),
                 "rawParentTransform":comp.get("parentTransform"),
                 "controlBinding":comp.get("controlBinding")}
            by_mesh[filename].append(item)
    return by_mesh
def run(apply=False):
    inventory=json.loads(ORIGINAL.read_text("utf8"))["resources"]
    results={}
    pending=[]
    for vehicle,keys in KEYS.items():
        path=ASSETS/"vehicles"/(vehicle+".source-assembly.json")
        data=json.loads(path.read_text("utf8"))
        if data["vehicle"]!=vehicle:raise ValueError("Manifest vehicle identity")
        graph_path=ORIGINAL.parent/"entity_graph_report.json"
        graph_keys=[]
        if graph_path.is_file():
            graph=json.loads(graph_path.read_text("utf8"))
            label="mt28" if vehicle=="mahir_mt28" else "supron"
            known_paths={inventory[k]["depotPath"].lower() for k in keys}
            for i,entry in enumerate(graph["vehicleEntities"][label]):
                if not entry["decoded"] or not entry["rawSHA256"]:
                    raise ValueError("Original RED4 entity graph incomplete")
                if entry["sourceDepotPath"].lower() in known_paths:
                    continue
                key="graph_"+label+"_"+str(i)
                inventory[key]={"json":entry["json"],"raw":entry["raw"],
                  "sha256":entry["rawSHA256"],"depotPath":entry["sourceDepotPath"]}
                graph_keys.append(key)
        all_keys=tuple(keys)+tuple(graph_keys)
        index=index_components(inventory,all_keys)
        matched=unresolved=0
        for part in data["parts"]:
            mesh=part["id"].lower()+".mesh"
            candidates=index.get(mesh,[])
            unique={json.dumps((c["rawLocalTransform"],c["rawParentTransform"]),
                               sort_keys=True) for c in candidates}
            status=("MISSING" if not candidates else
                   "AMBIGUOUS" if len(unique)>1 else "SOURCE_MATCH")
            part["originalRED4SourceBindings"]=candidates
            part["originalTransformSourceStatus"]=status
            part["originalTransformProvenanceVerified"]=(status=="SOURCE_MATCH")
            part["originalTransformAppliedToRuntime"]=False
            if status=="SOURCE_MATCH":matched+=1
            else:unresolved+=1
        data["originalComponentTransformEvidenceVerified"]=(unresolved==0)
        data["originalTransformsVerified"]=False
        data["runtimeCompoundAssemblyImplemented"]=False
        pending.append((path,json.dumps(data,indent=2,ensure_ascii=False)+"\n"))
        results[vehicle]={"parts":len(data["parts"]),"sourceMatched":matched,
               "unresolved":unresolved,"sourceEntities":list(keys),
               "originalRuntimeTransformsApplied":False,
               "missing":[p["id"] for p in data["parts"]
                          if p["originalTransformSourceStatus"]=="MISSING"],
               "ambiguous":[p["id"] for p in data["parts"]
                            if p["originalTransformSourceStatus"]=="AMBIGUOUS"]}
    if apply:
        for path,body in pending:
            previous=path.read_bytes()
            target=body.encode("utf8")
            if previous==target:continue
            backup=REPORT.parent/"vehicle_component_backups"/(path.name+"."+digest(path)[:12]+".bak")
            backup.parent.mkdir(parents=True,exist_ok=True)
            if backup.exists() and backup.read_bytes()!=previous:
                raise ValueError("Backup conflict "+str(backup))
            if not backup.exists():backup.write_bytes(previous)
            temp=path.with_suffix(path.suffix+".red4_tmp")
            if temp.exists():raise FileExistsError(temp)
            try:
                temp.write_bytes(target)
                os.replace(temp,path)
            finally:temp.unlink(missing_ok=True)
    summary={"schema":"northstar.vehicle.red4-component-transform-evidence.v1",
        "sourceArchiveModified":False,"appliedSourceBindingsToManifests":apply,
        "sourceSpatialParityInPlayerVerified":False,"vehicles":results}
    REPORT.parent.mkdir(parents=True,exist_ok=True)
    REPORT.write_text(json.dumps(summary,indent=2,ensure_ascii=False)+"\n","utf8")
    print(json.dumps({k:{"parts":v["parts"],"matched":v["sourceMatched"],
        "unresolved":v["unresolved"]} for k,v in results.items()}))
    return summary
if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--apply",action="store_true")
    run(parser.parse_args().apply)

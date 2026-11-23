#!/usr/bin/env python3
"""Audit exact RED4 appearance material dependencies for the source-backed variants."""
from pathlib import Path
import json,re,hashlib
ROOT=Path(__file__).resolve().parents[2]
STAGE=ROOT/"out/qa/cp77_real_variants"
D=STAGE/"extracted_varied"
def refs(node):
    if isinstance(node,dict):
        path=node.get("DepotPath")
        if isinstance(path,dict) and isinstance(path.get("$value"),str):
            yield path["$value"]
        for val in node.values():yield from refs(val)
    elif isinstance(node,list):
        for v in node:yield from refs(v)
def from_json(f):
    d=json.loads(f.read_text("utf8"))["Data"]["RootChunk"]
    rawpath=str(f.relative_to(D)).replace(".mesh.json",".mesh")
    appearances=d.get("appearances",[])
    preferred=next((a.get("Data",{}) for a in appearances
                    if a.get("Data",{}).get("name",{}).get("$value")=="default"),
                   appearances[0].get("Data",{}) if appearances else {})
    entries=d.get("materialEntries",[])
    by_name={a.get("name",{}).get("$value"):a.get("index") for a in entries}
    mats=d.get("localMaterialBuffer",{}).get("materials",[]) if d.get("localMaterialBuffer") else []
    segments=[]
    for source_name in preferred.get("chunkMaterials",[]):
        name=source_name.get("$value")
        index=by_name.get(name)
        material=mats[index] if index is not None and index<len(mats) else {}
        sources=list(dict.fromkeys(refs(material)))
        segments.append({"source_material":name,"material_index":index,
                         "deps":sources,
                         "mlsetup":next((p for p in sources if p.lower().endswith(".mlsetup")),None),
                         "mlmask":next((p for p in sources if p.lower().endswith(".mlmask")),None),
                         "normal":next((p for p in sources if p.lower().endswith("_n01.xbm") or p.lower().endswith("_nd.xbm")),None),
                         "images":[p for p in sources if p.lower().endswith(".xbm")]})
    return {"source":rawpath,"sections":segments,
            "mesh":str(f).replace(".json",""),
            "source_sha256":hashlib.sha256(Path(str(f).replace(".json","")).read_bytes()).hexdigest()}
def main():
    items={}
    dependencies=set()
    for f in sorted(D.rglob("*.mesh.json")):
        # WolvenKit convert/serialize may also emit root-level JSON copies
        # outside the actual extracted mesh hierarchy. Ignore those copies.
        if not Path(str(f).removesuffix(".json")).is_file():
            continue
        item=from_json(f)
        items[f.name.removesuffix(".mesh.json")]=item
        for sec in item["sections"]:
            dependencies.update(x for x in sec["deps"] if x.endswith((".mlsetup",".mlmask",".xbm")))
    inventory={"schema":"northstar.cp77.source_material_dependencies.v1",
               "items":items,"dependencies":sorted(dependencies)}
    output=STAGE/"source_material_dependencies.json"
    output.write_text(json.dumps(inventory,indent=2,ensure_ascii=False)+"\n","utf8")
    print('ASSETS',len(items),'DEPENDENCIES',len(dependencies))
    defaults=[x for x in dependencies if x.lower().endswith(".mlsetup")]
    normals=[x for x in dependencies if x.lower().endswith(".xbm") and "_n01" in x.lower()]
    print('MLSETUPS',len(defaults),'ORIGINAL_NORMALS',len(normals))
    print('OUTPUT',output)
if __name__=="__main__":main()

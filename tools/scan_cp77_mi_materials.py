#!/usr/bin/env python3
"""Trace original REDengine material instance .mi references for the benchmark.

Never invent a material name: match each GLB submesh to the authored RED4
chunkMaterials entry and materialEntries index. Materials not resolved by
a real source dependency remain explicitly marked as missing.
"""
from __future__ import annotations
from collections import Counter
import argparse
import json
from pathlib import Path
import re
import sys
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.expand_cp77_material_textures import read_mesh
from tools.dev.cp77_glb_parts_to_ydr import source_section_index
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
RAW=PROJECT/"cp77_bench_raw"
MIRAW=PROJECT/"cp77_mi_raw"
MANIFEST=PROJECT/"cp77_mi_selection.json"

def plan():
    scene=json.loads((PROJECT/"official_benchmark_manifest.json").read_text(encoding="utf8"))
    references={}
    frequency=Counter()
    for ref,drawable in scene["assets"].items():
        doc=read_mesh(ref)
        if doc is None:continue
        entries={item["name"]["$value"]:item for item in doc.get("materialEntries",[])}
        local=doc.get("localMaterialBuffer",{}).get("materials",[])
        external=doc.get("externalMaterials",[])
        names=drawable.get("source_material_slots",[])
        for part_i,part in enumerate(drawable["original_sections"]):
            index=source_section_index(part["mesh_name"],part_i)
            if index>=len(names):continue
            name=names[index]
            entry=entries.get(name)
            if entry is None:continue
            material_index=int(entry.get("index",-1))
            if entry.get("isLocalInstance"):
                if not 0<=material_index<len(local):continue
                path=local[material_index].get("baseMaterial",{}).get(
                    "DepotPath",{}).get("$value","")
            else:
                if not 0<=material_index<len(external):continue
                path=external[material_index].get("DepotPath",{}).get("$value","")
            if isinstance(path,str) and path.endswith(".mi"):
                references[ref+"|"+name]=path
                frequency[path]+=1
    data={"schema":"northstar.cp77.red4.mi-selection.v1",
          "selected":sorted(frequency,key=lambda x:(-frequency[x],x)),
          "source_material_instance_refs":references,
          "usage_frequency":dict(frequency)}
    MANIFEST.write_text(json.dumps(data,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    return {"unique_material_instance_paths":len(frequency),
            "submesh_mi_associations":len(references)}

def analyze():
    data=json.loads(MANIFEST.read_text(encoding="utf8"))
    parsed={}
    for ref in data["selected"]:
        path=MIRAW/Path(ref).with_suffix(".mi.json")
        if path.is_file():
            parsed[ref]=json.loads(path.read_text(encoding="utf8"))["Data"]["RootChunk"]
    kinds=Counter()
    values=Counter()
    for m in parsed.values():
        kinds[m.get("$type","?")]+=1
        for item in m.get("values",[]):
            for k,payload in item.items():
                if k.startswith("$"):continue
                if isinstance(payload,dict):
                    candidate=payload.get("DepotPath",{}).get("$value","")
                    if isinstance(candidate,str):
                        if candidate.endswith(".xbm"):values["xbm"]+=1
                        elif candidate.endswith(".mlsetup"):values["mlsetup"]+=1
                        elif candidate.endswith(".mi"):values["mi"]+=1
    return {"decoded":len(parsed),"expected":len(data["selected"]),
            "types":dict(kinds),"direct_refs":dict(values)}

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--analyze",action="store_true")
    args=parser.parse_args()
    print(json.dumps(analyze() if args.analyze else plan(),ensure_ascii=False,indent=2))

#!/usr/bin/env python3
"""Import genuine RED4 worldInstancedMeshNode transforms.

RED4 stores one InnerNode material/mesh and a corresponding TransformRange.
Each WorldTransform Position is a 64-bit fixed-point 17-fractional-bits value.
The cooked transforms are WORLD transforms, so no additional nodeData transform
must be applied. Retains provenance and bounding-box validation.
"""
from __future__ import annotations
from collections import Counter
import json
from pathlib import Path
import math

PROJECT=Path(__file__).resolve().parents[2]/"Projects/CyberpunkRendererBenchmark"
SECTORS=PROJECT/"benchmark_elcoyote_sectors"
ORIGIN=(-1260.774536,-981.771790,11.589195)
MAX_RANGE=185.0
FIXED_DENOM=131072.0

def instanced_rows(source=SECTORS,origin=ORIGIN,radius=MAX_RANGE):
    rows=[]
    issues=Counter()
    for filename in sorted(source.rglob("*.streamingsector.json")):
        d=json.loads(filename.read_text(encoding="utf-8"))["Data"]["RootChunk"]
        for idx,chunk in enumerate(d["nodes"]):
            node=chunk.get("Data",{})
            if node.get("$type")!="worldInstancedMeshNode" or node.get("isVisibleInGame",1)==0:
                continue
            buffer=node.get("buffer",{}).get("Data",{})
            inner=buffer.get("InnerNodes",[])
            ranges=buffer.get("TransformRanges",[])
            transforms=node.get("cookedWorldTransformsBuffer",{}).get("Data",{}).get("Transforms",[])
            if len(inner)!=len(ranges):
                issues["range_node_count_mismatch"]+=1
                continue
            for j,(item,ran) in enumerate(zip(inner,ranges)):
                ref=item.get("mesh",{}).get("DepotPath",{}).get("$value","")
                if not isinstance(ref,str) or not ref.endswith(".mesh"):
                    issues["missing_mesh_reference"]+=1
                    continue
                first=int(ran.get("transformIndex",-1))
                count=int(ran.get("transformCount",0))
                if first<0 or count<0 or first+count>len(transforms):
                    issues["invalid_transform_range"]+=1
                    continue
                bbox=item.get("groupWorldBoundingBox",{})
                lo=bbox.get("Min",{})
                hi=bbox.get("Max",{})
                for slot in range(first,first+count):
                    info=transforms[slot]
                    world=info["transform"]
                    p=[int(world["Position"][axis]["Bits"])/FIXED_DENOM
                       for axis in ("x","y","z")]
                    if not all(math.isfinite(x) for x in p):continue
                    if abs(p[0]-origin[0])>radius or abs(p[1]-origin[1])>radius:
                        issues["outside_sector_radius"]+=1
                        continue
                    if p[2]<-40 or p[2]>150:
                        issues["outside_height_range"]+=1
                        continue
                    try:
                        inside=all(float(lo[axis])-.05<=p[k]<=float(hi[axis])+.05
                                   for k,axis in enumerate("XYZ"))
                    except (TypeError,ValueError,KeyError):
                        inside=False
                    if not inside:issues["bbox_position_mismatch"]+=1
                    quat=world.get("Orientation",{})
                    q=[float(quat.get(axis, 1 if axis=="r" else 0))
                       for axis in ("i","j","k","r")]
                    scale=info.get("scale") or {}
                    s=[float(scale.get(axis,1)) for axis in "XYZ"]
                    if not all(math.isfinite(v) for v in q+s):
                        issues["invalid_orientation_scale"]+=1
                        continue
                    rows.append({
                        "mesh":ref.replace("/","\\"),
                        "node_type":"worldInstancedMeshNode",
                        "source_sector":filename.name.removesuffix(".json"),
                        "source_node_idx":idx,
                        "source_instance_idx":j,
                        "instance_slot":slot,
                        "source_position":p,
                        "source_orientation":q,
                        "source_scale":s,
                        "instanced_transform_bbox_valid":inside
                    })
    return rows,dict(issues)

if __name__=="__main__":
    rows,problems=instanced_rows()
    unique=Counter(x["mesh"] for x in rows)
    print(json.dumps({
        "source_cooked_world_instances":len(rows),
        "source_meshes":len(unique),
        "by_category":dict(Counter(
            "architecture" if "\\architecture\\" in r["mesh"] else
            "street" if "\\street\\" in r["mesh"] else "other"
            for r in rows)),
        "issues":problems,
        "actual_world_transform_source":"RED4 fixed-point WorldPosition, /131072"
    },ensure_ascii=False,indent=2))

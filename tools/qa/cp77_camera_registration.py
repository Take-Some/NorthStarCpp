#!/usr/bin/env python3
"""Source-backed RED4 benchmark marker discovery and camera-space conversion.

A scene/quest reference to #benchmark_sm_scene alone is NOT a world transform.
Only an original decoded RED4 object containing BOTH the exact NodeRef and its
transform can resolve the marker. No nearest-mesh or location estimate is used.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PROJECT = ROOT.parent / "Projects/CyberpunkRendererBenchmark"
NAME = "#benchmark_sm_scene"
ORIGIN_RED = (-1260.774536, -981.771790, 11.589195)
SOURCE_DIRS = (
    ROOT / "out/qa/cp77_opt_round7/world_marker_source/raw",
    PROJECT / "benchmark_game_original",
    PROJECT / "benchmark_elcoyote_sectors",
    PROJECT / "benchmark_hlod_sectors",
    ROOT / "out/qa/cp77_opt_round6/world_marker_probe/raw",
)

def value(obj):
    return obj.get("$value") if isinstance(obj, dict) else obj

def xyz(obj):
    if isinstance(obj, dict):
        return tuple(float(obj[x]) for x in "XYZ")
    if isinstance(obj, (list, tuple)) and len(obj) >= 3:
        return tuple(float(x) for x in obj[:3])
    raise ValueError("Expected RED4 Vector3/Vector4 XYZ")

def quat(obj):
    if isinstance(obj, dict):
        q = tuple(float(obj[x]) for x in ("i", "j", "k", "r"))
    elif isinstance(obj, (list, tuple)) and len(obj) == 4:
        q = tuple(map(float, obj))
    else:
        raise ValueError("Expected RED4 quaternion i/j/k/r")
    norm = math.sqrt(sum(v * v for v in q))
    if not 0.999 <= norm <= 1.001:
        raise ValueError("Non-unit source marker quaternion")
    return tuple(v/norm for v in q)

def reference_matches(node):
    if isinstance(node, dict):
        if node.get("$type") == "NodeRef" and value(node) == NAME:
            return True
        return any(reference_matches(v) for v in node.values())
    if isinstance(node, list):
        return any(reference_matches(v) for v in node)
    return False

def candidates_from_file(path):
    raw = path.read_bytes()
    if NAME.encode("utf-8") not in raw:
        return []
    data = json.loads(raw.decode("utf-8"))
    # Marker provenance is accepted only from a decoded, identifiable original
    # CR2W source, never from a hand-authored position-only JSON approximation.
    if (not isinstance(data,dict) or
        not isinstance(data.get("Header"),dict) or
        "GameVersion" not in data["Header"] or
        not isinstance(data.get("Data"),dict) or
        "RootChunk" not in data["Data"]):
        return []
    digest = hashlib.sha256(raw).hexdigest()
    result = []
    # Cooked RED4 streaming sectors store scene marker *definitions* in nodes[],
    # their placed world transforms in nodeData.Data[] (via nodeIdx), and full
    # registered NodeRefs in nodeRefs[]. These arrays are NOT index-aligned.
    # Resolve by exact unique marker debugName and scnSceneMarker data type,
    # and require the full intended NodeRef in the SAME original sector.
    chunk=data["Data"]["RootChunk"]
    if chunk.get("$type")=="worldStreamingSector":
        matches=[(i,str(ref.get("$value",""))) for i,ref in
                 enumerate(chunk.get("nodeRefs",[])) if isinstance(ref,dict)
                 and isinstance(ref.get("$value"),str) and
                 ref["$value"].endswith("/"+NAME)]
        if len(matches)==1:
            ref_index,full_ref=matches[0]
            defs=[(i,n.get("Data",{})) for i,n in enumerate(chunk.get("nodes",[]))
                  if n.get("Data",{}).get("$type")=="worldStaticMarkerNode"
                  and n.get("Data",{}).get("debugName",{}).get("$value")==NAME[1:]
                  and n.get("Data",{}).get("data",{}).get("Data",{}).get("$type")=="scnSceneMarker"]
            if len(defs)==1:
                node_idx,node=defs[0]
                placements=[(i,entry) for i,entry in enumerate(
                    chunk.get("nodeData",{}).get("Data",[]))
                    if int(entry.get("nodeIdx",-1))==node_idx]
                if len(placements)==1:
                    place_idx,entry=placements[0]
                    trans=entry["transform"]
                    global_id=int(entry.get("globalNodeId",{}).get("hash","0"))
                    if global_id and isinstance(trans,dict):
                        result.append({
                            "node_ref":NAME,
                            "full_node_ref":full_ref,
                            "node_ref_index":ref_index,
                            "red4_position_xyz":list(xyz(trans["position"])),
                            "red4_quaternion_xyzw":list(quat(trans["orientation"])),
                            "source_path":str(path),
                            "source_sha256":digest,
                            "source_record":"Data/RootChunk/nodeData/Data/"+str(place_idx),
                            "node_definition_index":node_idx,
                            "source_prefab_hash":node.get("sourcePrefabHash"),
                            "world_global_node_id":str(global_id),
                            "marker_data_type":"scnSceneMarker",
                            "source_binding":"unique scene-marker definition, exact named full NodeRef and unique placed nodeIdx within original CR2W sector",
                        })
        # Avoid recursively walking huge sectors and confusing an unrelated
        # reference from an authoring command with a placed scene marker.
        return result
    # Other RED4 resource kinds only refer to the marker; references are not
    # evidence of its world placement, so return no candidate.
    return result

def probe(paths):
    inspected = 0
    found = []
    for root in paths:
        if root.is_file():
            files = [root]
        elif root.is_dir():
            files = root.rglob("*.json")
        else:
            continue
        for f in files:
            if f.name.endswith(".backup.json") or f.suffix != ".json":
                continue
            inspected += 1
            found.extend(candidates_from_file(f))
    distinct = {(tuple(c["red4_position_xyz"]), tuple(c["red4_quaternion_xyzw"]))
                for c in found}
    return {
        "schema": "northstar.cp77.marker-provenance.v1",
        "marker": NAME,
        "status": "SOURCE_RESOLVED" if len(distinct) == 1 else
                  "AMBIGUOUS" if len(distinct) > 1 else "UNRESOLVED",
        "source_files_examined": inspected,
        "candidates": found,
        "no_nearest_geometry_fallback": True,
    }

def rotate(q, v):
    x,y,z,w = q
    tx,ty,tz = (2*(y*v[2]-z*v[1]), 2*(z*v[0]-x*v[2]), 2*(x*v[1]-y*v[0]))
    return (v[0]+w*tx+y*tz-z*ty,
            v[1]+w*ty+z*tx-x*tz,
            v[2]+w*tz+x*ty-y*tx)

def multiply(a, b):
    ax,ay,az,aw=a; bx,by,bz,bw=b
    return (aw*bx+ax*bw+ay*bz-az*by,
            aw*by-ax*bz+ay*bw+az*bx,
            aw*bz+ax*by-ay*bx+az*bw,
            aw*bw-ax*bx-ay*by-az*bz)

def registered_pose(marker, local_q, local_xyz):
    world_q = multiply(marker["red4_quaternion_xyzw"], local_q)
    p = rotate(marker["red4_quaternion_xyzw"], local_xyz)
    world = tuple(float(marker["red4_position_xyz"][i])+p[i] for i in range(3))
    # RED4 X/Y/Z to NorthStar X/Z/-Y, consistent with imported geometry origin.
    ns = (world[0]-ORIGIN_RED[0], world[2]-ORIGIN_RED[2],
          -(world[1]-ORIGIN_RED[1]))
    return ns, world_q

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--source",type=Path,action="append",
                    help="Original decoded RED4 JSON files or roots (repeatable)")
    ap.add_argument("--output",type=Path,
        default=ROOT/"out/qa/cp77_opt_round7/camera_marker_source_audit.json")
    args=ap.parse_args()
    report=probe(args.source or SOURCE_DIRS)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    print(json.dumps({k:v if k!="candidates" else v[:5] for k,v in report.items()},
                     ensure_ascii=False,indent=2))
    return 0 if report["status"]=="SOURCE_RESOLVED" else 2

if __name__=="__main__":
    raise SystemExit(main())

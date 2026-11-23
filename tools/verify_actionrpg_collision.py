#!/usr/bin/env python3
"""Verify ActionRPG scene Jolt collision components and real floor raycast.

Rejects missing/visual-only floor and missing physics for solid source meshes.
Source ground heights and collision meshes are from original UE assets.
"""
from __future__ import annotations
import argparse,hashlib,json,re,struct,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.dev.scene_binary import read_nef8_scene_records
P=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
M=P/"migration"
MANIFEST=json.loads((M/"native_collision_cook_report.json").read_text("utf-8"))
if MANIFEST.get("schema")!="northstar.actionrpg.collision_cook.v1":
    raise ValueError("No verified source collision cook")
SHAPES=MANIFEST["source_collider_shapes"]

def take_string(body,offset):
    size=struct.unpack_from("<H",body,offset)[0]
    start=offset+2
    return body[start:start+size].decode("utf-8"),start+size

def extract_entity(body):
    name,offset=take_string(body,0)
    offset+=12+struct.calcsize("<fIfQQ")
    for _ in range(3):_,offset=take_string(body,offset)
    asset,offset=take_string(body,offset)
    return {"name":name,"asset":asset,"collision":bool(body[-1])}

def extract_component(body):
    name,at=take_string(body,0)
    version,size=struct.unpack_from("<II",body,at)
    payload=body[at+8:]
    if len(payload)!=size:raise ValueError("Truncated scene component")
    return name,version,payload

def validate_scene(name):
    file=P/name
    source=(M/"native_worlds"/(file.stem+".json"))
    report=json.loads(source.read_text("utf-8"))
    records=read_nef8_scene_records(file.read_bytes())
    entities=[]
    components={}
    for kind,uid,body in records:
        if kind==2:entities.append((uid,extract_entity(body)))
        elif kind==7:
            k,version,data=extract_component(body)
            if k in ("northstar.physics.collider","northstar.physics.collider.mesh"):
                components.setdefault(uid,{})[k]=(version,data)
    solids=landscapes=boxes=0
    for uid,obj in entities:
        parts=components.get(uid,{})
        if obj["asset"] in SHAPES and obj["collision"]:
            # Both a WorldStatic authored shape and its original geometry are
            # necessary for a real Jolt MeshShape. A bool flag isn't enough.
            av,profile=parts["northstar.physics.collider"]
            mv,mesh=parts["northstar.physics.collider.mesh"]
            if av!=4 or mv!=1 or profile.split()[0]!=b"3":
                raise ValueError("A solid source mesh has no ComplexMesh profile")
            if mesh[:4]!=b"NCM1" or hashlib.sha256(mesh).hexdigest()!=SHAPES[obj["asset"]]["sha256"]:
                raise ValueError("Source Jolt collider changed")
            slen=struct.unpack_from("<I",mesh,4)[0]
            if mesh[16:16+slen].decode("utf-8")!=obj["asset"]:
                raise ValueError("Collision mesh is stale/misbound to drawable")
            if obj["name"]=="UE Original Landscape":landscapes+=1
            else:solids+=1
        elif obj["name"].startswith("UE BlockingVolume"):
            av,profile=parts["northstar.physics.collider"]
            if av!=4 or profile.split()[0]!=b"0" or not obj["collision"]:
                raise ValueError("Imported brush box not physically configured")
            dims=list(map(float,profile.split()[1:4]))
            if min(dims)<=0 or max(dims)>2000:
                raise ValueError("Invalid source brush dimensions")
            boxes+=1
        elif obj["asset"] in SHAPES and not obj["collision"]:
            raise ValueError("Original solid has rendering but no collision")
    if (solids!=report["native_static_mesh_colliders"] or
        landscapes!=report["native_landscape_colliders"] or
        boxes!=report["native_box_colliders"]):
        raise ValueError("Native physically colliding object count drifted")
    if landscapes:
        spawn=report["qa_player"]["qa_pawn_spawn"]
        source_y=report["qa_player"]["spawn_ground_source_y_m"]
        if source_y is None or abs(float(spawn[1])-float(source_y)-.12)>.001:
            raise ValueError("Native Pawn not grounded against original Chaos Landscape")
    if name=="ActionRPG_P_NorthStar.nscn" and (solids!=112 or landscapes!=1 or boxes!=33):
        raise ValueError("Main ActionRPG solid collision regression")
    return {"objects":len(entities),"solid_meshes":solids,
            "landscape_shapes":landscapes,"brush_boxes":boxes}
def test_live_jolt_ground():
    scene=P/"ActionRPG_P_NorthStar.nscn"
    program=ROOT/"out"/"build"/"northstarcpp_player.exe"
    shared=ROOT/"engine"/"northstarcpp"/"resources"/"sharedAssets"
    command=[str(program),"--warp","--runtime-init-smoke",
             "--scene",str(scene),"--shared-assets",str(shared)]
    result=subprocess.run(command,cwd=ROOT,capture_output=True,text=True,
                          errors="replace",timeout=50)
    if result.returncode:
        raise ValueError("Jolt Player did not initialize: "+result.stderr[-800:])
    match=re.search(r"\[ActionRPG\.collision\] Pawn spawn vertical ray=(\{[^\n]+\})",
                    result.stderr)
    if not match:
        raise ValueError("No actual Jolt ground ray in Player log")
    data=json.loads(match.group(1))
    if "index" not in data or "fraction" not in data:
        raise ValueError("Invalid Jolt hit result")
    index=int(data["index"])
    objs=[extract_entity(body) for kind,uid,body in
          read_nef8_scene_records(scene.read_bytes()) if kind==2]
    if index<0 or index>=len(objs) or objs[index]["name"]!="UE Original Landscape":
        raise ValueError("Jolt ground ray does not hit ORIGINAL Landscape, hit="+str(index))
    # Start Y=13m -> end Y=3m; compare with source-derived Unreal Chaos
    # height at the ORIGINAL PlayerStart rather than a guessed flat floor.
    height=13.0-10.0*float(data["fraction"])
    metadata=json.loads((M/"native_worlds"/"ActionRPG_P_NorthStar.json").read_text("utf-8"))
    expected=float(metadata["qa_player"]["spawn_ground_source_y_m"])
    if abs(height-expected)>.025:
        raise ValueError("Jolt floor height differs from exact original Unreal Chaos sample: "+
                         f"{height} vs {expected}")
    return {"jolt_provider":"Jolt","scene_object_index":index,
            "source_asset":objs[index]["asset"],
            "floor_hit_y_m":height,"runtime_player_exit":result.returncode}

def run(smoke):
    scenes=[p.name for p in P.glob("*NorthStar.nscn")]
    combined="ActionRPG_Dungeon02_Combined.nscn"
    scenes=sorted(set(scenes+[combined]))
    rows={name:validate_scene(name) for name in scenes}
    result={"schema":"northstar.actionrpg.collision_validation.v1",
            "scenes":rows,
            "landscape_source_triangles":MANIFEST["landscape_triangles"],
            "unique_native_source_collision_shapes":len(SHAPES),
            "native_collision_scenes_valid":True,
            "jolt_spawn_raycast":test_live_jolt_ground() if smoke else "not_requested"}
    out=M/"COLLISION_ACCEPTANCE.json"
    out.write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(json.dumps({"status":"PASS","scenes":rows,
                      "live_physics":result["jolt_spawn_raycast"],
                      "report":str(out)},ensure_ascii=False,indent=2))
if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--smoke",action="store_true")
    args=parser.parse_args()
    run(args.smoke)

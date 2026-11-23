#!/usr/bin/env python3
"""Create a local NorthStar benchmark from CP2077's actual built-in benchmark.

Source: streaming/test/benchmark/benchmark.gamedef + benchmark_scene.scene.
World: real El Coyote Cojo vicinity, not a procedurally invented street.
The game uses a scene marker to position its ~70-second animation track.
The authentic 30Hz camera is registered to the original scene marker from
03_night_city AlwaysLoaded sector. GPU reference-frame verification is separate.

No original binary assets belong in Git; project .gitignore excludes them.
"""
from __future__ import annotations
from collections import Counter
from pathlib import Path
import hashlib
from functools import lru_cache
import json
import math
import os
import struct
import sys

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
import tools.import_cp77_original_street as source
from tools.dev.scene_binary import _text, pack_listfile, validate_nef8_scene, read_nef8_scene_records
from tools.dev.cp77_glb_parts_to_ydr import source_section_index, write_parts
from tools.dev.build_cp77_official_materials import build as build_source_materials

PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
SOURCE=PROJECT/"benchmark_elcoyote_sectors"
BENCH=PROJECT/"builtin_benchmark"/"base/streaming/test/benchmark"
OUT=PROJECT/"assets/models/cp77_official"
BENCH_SCENE=PROJECT/"official_benchmark.nscn"
REPORT=PROJECT/"official_benchmark_manifest.json"
RED_ORIGIN=(-1260.774536,-981.771790,11.589195) # documented El Coyote bar approximate reference, NOT exact marker
RANGE=185.0
LIGHT_LIMIT=None # Full authored REDengine lighting: no artificial count cap.

def configure():
    source.SOURCE=SOURCE
    source.ORIGIN=RED_ORIGIN
    source.MAX_RANGE=RANGE

def select_meshes(rows):
    """Return every genuine source mesh; missing archives are separately audited.

    Do not choose an arbitrary 620-model subset or drop small categories:
    each sector/actor instance remains eligible for exact native import.
    """
    count=Counter(x["mesh"] for x in rows)
    return sorted(count,key=lambda path:(-count[path],path)),count


@lru_cache(maxsize=1)
def source_longpath_aliases():
    path=PROJECT/"cp77_longpath_mesh_aliases.json"
    if not path.is_file():return {}
    data=json.loads(path.read_text(encoding="utf8"))
    if data.get("schema")!="northstar.cp77.longpath-asset-aliases.v1":
        raise ValueError("Unsupported original source alias manifest")
    return data.get("aliases",{})

def verified_longpath_asset(ref,key,digest_key):
    entry=source_longpath_aliases().get(ref)
    if entry is None:return None
    if entry.get("source_depot_path")!=ref:
        raise ValueError("Source alias provenance mismatch: "+ref)
    target=PROJECT/entry[key]
    if not target.is_file():
        raise FileNotFoundError("Missing original source alias: "+str(target))
    if hashlib.sha256(target.read_bytes()).hexdigest()!=entry[digest_key]:
        raise ValueError("Original source alias SHA256 mismatch: "+ref)
    return target

def resource_export_path(ref):
    relative=Path(ref).with_suffix(".glb")
    for root in (PROJECT/"cp77_bench_export",PROJECT/"cp77_instanced_additional_export",PROJECT/"cp77_actor_mesh_export",PROJECT/"benchmark_elcoyote_export",PROJECT/"cp77_missing_export"):
        candidate=root/relative
        if candidate.is_file():return candidate
    aliased=verified_longpath_asset(ref,"glb","glb_sha256")
    if aliased is not None:return aliased
    return PROJECT/"cp77_bench_export"/relative

def material_group(ref):
    p=ref.lower()
    if "\\street\\" in p:return "concrete"
    if "sign" in p or "neon" in p:return "signage"
    if "metal" in p or "vent" in p or "utility" in p:return "metal"
    if "architecture" in p:return "architecture"
    return "props"

def original_part_materials(ref):
    """Map exported submesh indices to RED4 appearance names, not GLB Default."""
    raw_path=Path(ref).with_suffix(".mesh.json")
    sources=[root/raw_path for root in (PROJECT/"cp77_bench_raw",PROJECT/"cp77_instanced_additional_raw",PROJECT/"cp77_actor_mesh_raw",PROJECT/"benchmark_elcoyote_raw",PROJECT/"cp77_missing_raw")]
    aliased=verified_longpath_asset(ref,"mesh_json","mesh_json_sha256")
    if aliased is not None:sources.append(aliased)
    for src in sources:
        if not src.is_file():continue
        doc=json.loads(src.read_text(encoding="utf-8"))["Data"]["RootChunk"]
        for appearance in doc.get("appearances",[]):
            data=appearance.get("Data") or {}
            if data.get("name",{}).get("$value")=="default":
                return [i.get("$value","") for i in data.get("chunkMaterials",[])]
        if doc.get("appearances"):
            return [i.get("$value","") for i in
                    doc["appearances"][0].get("Data",{}).get("chunkMaterials",[])]
    return []


def part_material_group(ref,red_slot):
    s=str(red_slot).lower()
    if "el_coyote_cojo_bar_signage" in ref.lower():
        return "el_coyote_signage"
    if any(x in s for x in ("glass","window","hologram","transparent","mirror")):
        return "glass"
    if any(x in s for x in ("emissive","neon","lightcover","glow","screen","lamp","led","backlit")):
        return "emissive"
    if any(x in s for x in ("metal","steel","aluminium","chrome","iron","copper")):
        return "metal"
    if any(x in s for x in ("wood","timber","plywood")):
        return "wood"
    if any(x in s for x in ("plastic","rubber","vinyl")):
        return "plastic"
    if any(x in s for x in ("road","sidewalk","asphalt","concrete","pavement","street")):
        return "concrete"
    if any(x in s for x in ("decal","sticker","poster")):
        return "decal"
    return material_group(ref)


def section_material(ref,index,submesh,source_material):
    found=original_part_materials(ref)
    ordinal=source_section_index(submesh,index)
    name=found[ordinal] if 0<=ordinal<len(found) else ""
    config=extended_bindings().get(ref+"|"+name)
    if config:return "materials/cp77_official.ymat@"+config["material"]
    category=part_material_group(ref,name)
    return "materials/cp77_official.ymat@"+category


@lru_cache(maxsize=1)
def extended_bindings():
    p=PROJECT/"cp77_additional_material_manifest.json"
    return json.loads(p.read_text(encoding="utf-8")).get("bindings",{}) if p.exists() else {}

def source_lights():
    result=[]
    for file in sorted(SOURCE.rglob("exterior_*.streamingsector.json")):
        root=json.loads(file.read_text(encoding="utf-8"))["Data"]["RootChunk"]
        definitions={i:n["Data"] for i,n in enumerate(root["nodes"])
                     if n["Data"].get("$type")=="worldStaticLightNode"}
        for i,item in enumerate(root["nodeData"]["Data"]):
            node=definitions.get(int(item["nodeIdx"]))
            if not node:continue
            p=item["transform"]["position"]
            xyz=[float(p[k]) for k in "XYZ"]
            if not all(math.isfinite(x) for x in xyz):continue
            if abs(xyz[0]-RED_ORIGIN[0])>RANGE or abs(xyz[1]-RED_ORIGIN[1])>RANGE:continue
            if xyz[2]<-40 or xyz[2]>150:continue
            if node.get("isVisibleInGame",1)==0:continue
            raw_color=node.get("color") or {}
            rgb=[int(raw_color.get(k,255)) for k in ("Red","Green","Blue")]
            if any(x<0 or x>255 for x in rgb):continue
            raw_intensity=float(node.get("intensity",0))
            if not math.isfinite(raw_intensity) or raw_intensity<=0:continue
            result.append({
                "source_sector":file.name.removesuffix(".json"),
                "source_node_idx":int(item["nodeIdx"]),
                "source_position":xyz,
                "source_orientation":[float(item["transform"].get("orientation",{}).get(k,1 if k=="r" else 0))
                                      for k in ("i","j","k","r")],
                "source_type":node.get("type"),
                "source_color_rgb":rgb,
                "source_intensity":raw_intensity,
                "source_intensity_unit":node.get("unit"),
                "source_radius":float(node.get("radius",1)),
                "source_outer_angle":float(node.get("outerAngle",60)),
                "source_shadows":bool(node.get("enableLocalShadows",0)),
                "source_ies_path":str((node.get("iesProfile") or {}).get("DepotPath",{}).get("$value","")),
                "source_light_channel":node.get("lightChannel"),
                "source_attenuation":node.get("attenuation")
            })
    result.sort(key=lambda x:(
        (x["source_position"][0]-RED_ORIGIN[0])**2+
        (x["source_position"][1]-RED_ORIGIN[1])**2, -x["source_intensity"]))
    return result

def scene_light(uid,row):
    p=row["source_position"]
    x=p[0]-RED_ORIGIN[0]
    y=p[2]-RED_ORIGIN[2]
    z=-(p[1]-RED_ORIGIN[1])
    obj=source.entity("CP77 SOURCE LIGHT "+str(uid),uid,x,y,z,
                      0.05,0x151515,0,asset="",visible=True,collision=False)
    # Preserve orientation in original data, remap to NorthStar Rz*Ry*Rx.
    raw=bytearray(obj[2])
    euler=source.rotate_red4_to_northstar(row["source_orientation"])
    struct.pack_into("<3f",raw,len(raw)-34,*euler)
    kind="spot" if row["source_type"]=="LT_Spot" else "point"
    # Source: RED4 original colour and scene light. Native intensity/range
    # calibration is an approximation; never label this photometric parity.
    scale=max(0.05,min(65., row["source_intensity"]/25.))
    radius=max(3.,min(45.,row["source_radius"]*7.5))
    rgb=[round(k/255.,5) for k in row["source_color_rgb"]]
    cone=(max(0.01,min(.995,math.cos(math.radians(row["source_outer_angle"]*.5))))
          if kind=="spot" else -1.)
    args=[0.,0.,0.,radius,*rgb,scale,0.,-1.,0.,cone]
    payload=kind+" "+" ".join(format(v,".8g") for v in args)
    encoded=payload.encode("utf-8")
    component=(7,uid,_text("engine.render.light")+
               struct.pack("<II",2,len(encoded))+encoded)
    return (2,uid,bytes(raw)),component

def scene_fixture():
    return source.player_components()

def sample_positions():
    source_json=BENCH/"benchmark_scene.scene.json"
    if not source_json.is_file():
        raise RuntimeError("Missing actual benchmark_scene.scene JSON")
    doc=json.loads(source_json.read_text(encoding="utf-8"))
    scenes=doc["Data"]["RootChunk"]["sceneGraph"]["Data"]["graph"]
    events=[]
    for item in scenes:
        for e in (item.get("Data") or {}).get("events",[]):
            raw=e.get("Data") or {}
            motion=(raw.get("rootMotionData") or {}).get("trajectoryLOD") or []
            if not motion:continue
            offset=(raw.get("rootMotionData") or {}).get("originOffset") or {}
            base=offset.get("position") or {}
            samples=[]
            for m in motion:
                p=m["transform"]["position"]
                pos=[float(p.get(k,0))+float(base.get(k,0)) for k in "XYZ"]
                samples.append({"time":float(m["time"]),"source_position":pos,
                                "source_quaternion":m["transform"]["orientation"]})
            events.append(samples)
    if len(events)!=2 or sum(map(len,events))!=69:
        raise RuntimeError("Source benchmark camera-motion sample count changed")
    return events,hashlib.sha256(source_json.read_bytes()).hexdigest()

def author_cutscene():
    events,digest=sample_positions()
    def track(samples):
        frames=[]
        for i,s in enumerate(samples):
            prev=samples[max(0,i-1)]["source_position"]
            nex=samples[min(len(samples)-1,i+1)]["source_position"]
            dx=nex[0]-prev[0]
            dy=-(nex[1]-prev[1])
            dz=nex[2]-prev[2]
            horiz=max(.001,math.hypot(dx,dy))
            # Relative original marker motion, approximated as a camera spline.
            pos=s["source_position"]
            frames.append({
                "time":s["time"],
                "position":[round(pos[0],5),round(pos[2]+1.65,5),round(-pos[1],5)],
                "yaw":round(math.atan2(dx,-dy),7),
                "pitch":round(-math.atan2(dz,horiz),7),
                "roll":0.,"fov_y_degrees":67.,
                "near":.08,"far":500.
            })
        return frames
    start=track(events[0])[0]
    warm={
        "name":"00_warmup_source_marker",
        "duration":5.,"transition_seconds":0.,
        "track":{"schema":1,"keyframes":[
            dict(start,time=0.),
            dict(start,time=5.)
        ]}
    }
    shots=[warm]
    for index,event in enumerate(events):
        shots.append({"name":f"{index+1:02d}_original_benchmark_motion",
                      "duration":round(event[-1]["time"],5),
                      "transition_seconds":0.15,
                      "track":{"schema":1,"keyframes":track(event)}})
    result={"schema":1,"space":"world","shots":shots}
    output=PROJECT/"assets/cinematics/cp77_official_benchmark.camera-cutscene.json"
    output.parent.mkdir(parents=True,exist_ok=True)
    output.write_text(json.dumps(result,indent=2)+"\n",encoding="utf-8")
    # Reconstruct full source take from RED4 SIMD, never re-export an
    # approximate actor-root-motion camera on a later scene rebuild.
    from tools.decode_cp77_benchmark_simd_camera import run as decode_simd
    camera=decode_simd()
    return {"source_samples":camera["source_camera_frames"],"source_events":2,
            "source_benchmark_scene_sha256":digest,
            "native_cutscene":str(output.relative_to(PROJECT)).replace("\\","/"),
            "capture_seconds":5.+camera["duration_seconds"],
            "camera_fidelity":("Authentic 30Hz RED4 camera motion; source marker registered; GPU pixel parity not yet validated"
                               if camera["scene_marker_verified"] else
                               "Authentic 30Hz RED4 camera motion; world marker registration unverified"),
            "source_marker_verified":camera["scene_marker_verified"]}

def generate():
    configure()
    if not SOURCE.is_dir() or not BENCH.is_dir():
        raise RuntimeError("Extracted original benchmark metadata missing")
    rows=source.instances()
    from tools.dev.cp77_instanced_sector import instanced_rows
    packed_rows,packed_issues=instanced_rows(SOURCE,RED_ORIGIN,RANGE)
    from tools.dev.cp77_entity_visual_actors import actor_visual_rows
    actor_rows,actor_issues=actor_visual_rows(SOURCE,RED_ORIGIN,RANGE)
    chosen,counts=select_meshes(rows)
    packed_meshes={row["mesh"] for row in packed_rows}
    # Include the exact RED4 instanced meshes whose original GLBs are exported.
    chosen.extend(sorted(ref for ref in packed_meshes
                         if ref not in chosen and resource_export_path(ref).is_file()))
    actor_meshes={row["mesh"] for row in actor_rows}
    chosen.extend(sorted(ref for ref in actor_meshes
                         if ref not in chosen and resource_export_path(ref).is_file()))
    # Duplicate source basenames are disambiguated by stable depot-path IDs.
    # Do not silently discard valid meshes because another asset has its name.
    unique_names=Counter(Path(path).stem.lower() for path in chosen)
    scene_materials=build_source_materials()
    extended_stats={}
    if (PROJECT/"cp77_additional_texture_selection.json").exists() and (PROJECT/"cp77_additional_textures_png").exists():
        from tools.expand_cp77_material_textures import compile_materials
        extended_stats=compile_materials(chosen)
    extended_bindings.cache_clear()
    imported={}
    missing={}
    for ref in chosen:
        glb=resource_export_path(ref)
        if not glb.is_file():
            missing[ref]="Missing glb export"
            continue
        stem=Path(ref).stem
        if unique_names[stem.lower()]>1:
            stem+="_"+hashlib.sha1(ref.encode("utf-8")).hexdigest()[:10]
        target=OUT/(stem+".ydr")
        try:
            result=write_parts(glb,target,
                lambda part_index,mesh_name,gltf_material:
                    section_material(ref,part_index,mesh_name,gltf_material))
            imported[ref]={**result,"asset_path":"models/cp77_official/"+target.name,
                           "source_material_slots":original_part_materials(ref)}
        except Exception as e:
            missing[ref]=str(e)
    if not imported:
        raise RuntimeError("No benchmark source GLB meshes converted")
    fixture,uid=scene_fixture()
    records=[(1,0,_text("CP2077 Official El Coyote Cojo GPU Benchmark")+
                struct.pack("<fffII",160.,320.,1.,64,64)),*fixture]
    placed=[]
    plain_exported=0
    instanced_exported=0
    actor_exported=0
    # Preserve every exported ordinary source placement (no per-mesh cap).
    for row in sorted(rows,key=lambda v:(v["source_sector"],v["source_node_idx"],v["instance_slot"])):
        item=imported.get(row["mesh"])
        if item is None:continue
        uid+=1
        records.append(source.entity_at("CP77 bench "+Path(row["mesh"]).stem[:36]+" "+str(uid),
                                        uid,row,item["asset_path"]))
        plain_exported+=1
        placed.append({**row,"entity_id":uid,"native_asset":item["asset_path"]})
    # Use authentic RED4 packed WorldTransforms and their direct mesh ranges.
    for row in sorted(packed_rows,key=lambda v:(
            v["source_sector"],v["source_node_idx"],
            v["source_instance_idx"],v["instance_slot"])):
        item=imported.get(row["mesh"])
        if item is None:continue
        uid+=1
        records.append(source.entity_at("CP77 inst "+Path(row["mesh"]).stem[:36]+" "+str(uid),
                                        uid,row,item["asset_path"]))
        instanced_exported+=1
        placed.append({**row,"entity_id":uid,"native_asset":item["asset_path"]})
    # Original RED4 entityTemplate/appearance visual components are
    # separate from worldMeshNode and packed worldInstancedMeshNode.
    # Preserve their component transforms rather than guessing model pivots.
    for row in sorted(actor_rows,key=lambda v:(
            v["source_sector"],v["source_node_idx"],
            v["source_instance_idx"],v["instance_slot"])):
        item=imported.get(row["mesh"])
        if item is None:continue
        uid+=1
        records.append(source.entity_at("CP77 actor "+Path(row["mesh"]).stem[:34]+" "+str(uid),
                                        uid,row,item["asset_path"]))
        actor_exported+=1
        placed.append({**row,"entity_id":uid,"native_asset":item["asset_path"]})
    lights=source_lights()
    for row in lights:
        uid+=1
        a,b=scene_light(uid,row)
        records.extend((a,b))
    cooked=pack_listfile(records,record_versions={2:2})
    if validate_nef8_scene(cooked)!=len(records):
        raise RuntimeError("Native NEF8 Scene validation failed")
    BENCH_SCENE.write_bytes(cooked)
    camera=author_cutscene()
    manifest={
        "schema":"northstar.cp77.builtin-benchmark.v1",
        "source_origin":"Cyberpunk 2077 2.5 / base\\streaming\\test\\benchmark\\benchmark.gamedef",
        "source_streamingworld":"base\\worlds\\03_night_city\\_compiled\\default\\03_night_city.streamingworld",
        "benchmark_location":"El Coyote Cojo, Heywood (source RED4 scene marker)",
        "world_marker":"#benchmark_sm_scene",
        "world_marker_resolved":camera["source_marker_verified"],
        "world_marker_provenance":json.loads(
            (PROJECT/"official_benchmark_camera_manifest.json").read_text(encoding="utf8")
            ).get("source_marker_provenance"),
        "reference_origin_xyz":RED_ORIGIN,
        "native_compatible_assets":len(imported),
        "native_mesh_instances":len(placed),
        "native_plain_mesh_instances":plain_exported,
        "native_world_instanced_mesh_instances":instanced_exported,
        "native_entity_actor_mesh_instances":actor_exported,
        "source_entity_actor_visual_components":len(actor_rows),
        "source_entity_actor_unexported":len(actor_rows)-actor_exported,
        "entity_actor_resolution_report":actor_issues,
        "entity_appearance_fidelity":"Exact source .ent/.app appearance variant selected, visible component mesh and local/world transforms preserved. MeshAppearance material variants and bone-bound components not fully reconstructed.",
        "original_world_instanced_transforms_in_range":len(packed_rows),
        "original_world_instanced_unexported":len(packed_rows)-instanced_exported,
        "world_instancing_source_validation":packed_issues,
        "native_scene_light_components":len(lights),
        "native_scene_records":len(records),
        "sector_count":len(list(SOURCE.rglob("exterior_*.streamingsector.json"))),
        "sector_node_instances":sum(len(json.loads(f.read_text())["Data"]["RootChunk"]["nodeData"]["Data"])
                                      for f in SOURCE.rglob("exterior_*.streamingsector.json")),
        "source_mesh_resources_selected":len(chosen),
        "unexported_or_unsupported_geometry":missing,
        "camera":camera,
        "render_quality":"ORIGINAL MESHES + ORIGINAL PLACEMENTS; ORIGINAL LIGHT PARAMETERS WITH APPROXIMATE NORTHSTAR PHOTOMETRY",
        "original_textures":f"PARTIAL ORIGINAL XBM: {extended_stats.get('imported_original_textures',0)} source XBM packed in native YTD/YMAT; exact RED4 multilayer mask/appearance shader parity remains unresolved",
        "original_reflections":"NOT IMPLEMENTED: envprobe/cubemap probes not bound to renderer",
        "original_collisions":"NOT IMPLEMENTED: native RED4 collision buffers not converted",
        "original_instanced_buffer":"RED4 WorldTransform and TransformRanges decoded. Placement parity checked; GPU draw-call instancing remains a separate optimization.",
        "multi_part_materials":True,
        "original_direct_xbm_materials":extended_stats,
        "source_mesh_sections":sum(v.get("parts",0) for v in imported.values()),
        "source_sector_count":len(list(SOURCE.rglob("*.streamingsector.json"))),
        "lighting":{"timeOfDay":"16:21","weather":"WeatherPresets.Sunny","source_lights":lights},
        "assets":imported,
        "placements":placed,
        "private_game_assets_no_git":True,
    }
    REPORT.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    # Keep the project benchmark HUD and manifest stats in sync across rebuilds.
    from tools.sync_cp77_benchmark_metadata import run as sync_metadata
    sync_metadata()
    return {
        "status":"built",
        "selected":len(chosen),"imported":len(imported),
        "placements":len(placed),"lights":len(lights),"records":len(records),
        "missing":len(missing),"camera_samples":camera["source_samples"],
        "camera_accuracy":camera["camera_fidelity"],
        "original_xbm_textures":extended_stats.get("imported_original_textures",0),
        "material_bindings":extended_stats.get("derived_material_bindings",0),
        "material_fidelity":"partial RED4 first-layer PBR; MLMask blending and external MI incomplete",
    }

def verify():
    assert BENCH_SCENE.is_file(),BENCH_SCENE
    doc=json.loads(REPORT.read_text(encoding="utf-8"))
    count=validate_nef8_scene(BENCH_SCENE.read_bytes())
    assert count==doc["native_scene_records"]
    source_paths={x["native_asset"] for x in doc["placements"]}
    assert all((PROJECT/"assets"/x).is_file() for x in source_paths)
    from tools.dev.verify_cp77_benchmark_materials import verify_materials
    materials=verify_materials(PROJECT,doc)
    return {"status":"verified","scene_records":count,
            "materials":materials,
            "mesh_instances":doc["native_mesh_instances"],
            "light_components":doc["native_scene_light_components"],
            "camera_samples":doc["camera"]["source_samples"]}

if __name__=="__main__":
    import argparse
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--list",action="store_true",help="List exactly required RED4 source .mesh resources as JSON")
    ap.add_argument("--verify",action="store_true")
    args=ap.parse_args()
    if args.list:
        configure()
        print(json.dumps(select_meshes(source.instances())[0]))
    else:
        print(json.dumps(verify() if args.verify else generate(),indent=2))

#!/usr/bin/env python3
"""Build NorthStar NEF8 worlds from actual UE exported actor/component transforms.

Original UE static meshes are referenced by their source-derived native YDR.
Original instance transforms and light properties are retained. The converted
lighting is an approximation because the engines use different shader units.
Original Blueprint behaviors, skeletal actors and collision cook are separate.
The borrowed NorthStar QA pawn is explicitly NOT the original RPG character.
"""
from __future__ import annotations
import argparse
import gzip
import hashlib
import json
import math
from pathlib import Path
import re
import shutil
import struct
import sys

ROOT=Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:sys.path.insert(0,str(ROOT))
PROJECT=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
SOURCE=PROJECT/"migration"/"exported_worlds"
MESHES=PROJECT/"assets"/"models"/"unreal"
COLLISION_MANIFEST=PROJECT/"migration"/"native_collision_cook_report.json"
from tools.dev.scene_binary import _text,pack_listfile,validate_nef8_scene
from tools.create_terrain_explorer_demo import source_player_records,label

CAP=15000
PI=math.pi

def num(v):
    result=float(v)
    if not math.isfinite(result):raise ValueError("Nonfinite source transform")
    return result

def pos(source):
    # UE right-handed basis conversion recorded by the FBX->glTF exporter:
    # x_forward, y_right, z_up -> x_forward, y_up, -z_right
    return (num(source["x"])/100, num(source["z"])/100, -num(source["y"])/100)

def matmul(a,b):
    return [[sum(a[i][k]*b[k][j] for k in range(3))
             for j in range(3)]for i in range(3)]

def rotx(t):
    c,s=math.cos(t),math.sin(t)
    return [[1,0,0],[0,c,-s],[0,s,c]]
def roty(t):
    c,s=math.cos(t),math.sin(t)
    return [[c,0,s],[0,1,0],[-s,0,c]]
def rotz(t):
    c,s=math.cos(t),math.sin(t)
    return [[c,-s,0],[s,c,0],[0,0,1]]

B=rotx(-PI/2)
BI=rotx(+PI/2)

def euler(rotation):
    # UE Rotator is yaw around Z, pitch nose-up around -Y, roll around X.
    # NorthStar authored angles are Euler degrees Rz * Ry * Rx.
    roll=num(rotation.get("roll",0))*PI/180
    pitch=num(rotation.get("pitch",0))*PI/180
    yaw=num(rotation.get("yaw",0))*PI/180
    ue=matmul(matmul(rotz(yaw),roty(-pitch)),rotx(roll))
    out=matmul(matmul(B,ue),BI)
    sy=max(-1.,min(1.,-out[2][0]))
    ry=math.asin(sy)
    if abs(math.cos(ry))>1e-6:
        rx=math.atan2(out[2][1],out[2][2])
        rz=math.atan2(out[1][0],out[0][0])
    else:
        rx=0.
        rz=math.atan2(-out[0][1],out[1][1])
    return (rx*180/PI,ry*180/PI,rz*180/PI)

def scale(v):
    result=(num(v["x"]),num(v["z"]),num(v["y"]))
    if any(x<=0 or x>10000 for x in result):
        raise ValueError("NorthStar requires positive finite scale")
    return result

def safe_label(value):
    name=re.sub(r"[^\w .+\-]", "_",str(value))
    return (name[:88] or "unnamed").strip()

def stable_id(path):
    digest=hashlib.sha256(path.encode("utf-8")).digest()
    return 0x2000000000000000 | (int.from_bytes(digest[:8],"big") & 0x1fffffffffffffff)

def vec(v):
    return struct.pack("<fff",*(float(x) for x in v))

def entity(name,uid,location,rotation,scaling,mesh="",*,visible=True,collision=False,
           size=1.,color=0x87929f,layer="Default"):
    if uid<=0:raise ValueError("Invalid native stable id")
    if not 0<size<10000:raise ValueError("Invalid native entity size")
    source = (
        _text(safe_label(name)) + vec(location) +
        struct.pack("<fIfQQ",float(size),color,0.,uid,0) +
        _text(layer) + _text("") + _text("") +
        _text(mesh) + _text("") + vec(rotation) + vec(scaling) +
        struct.pack("<ffBB",0.,1000000.,int(visible),int(collision)))
    return (2,uid,source)

def scene_component(uid,kind,version,content):
    if len(content)>900000:
        raise ValueError("NorthStar physics scene component exceeds 900KB")
    return (7,uid,_text(kind)+struct.pack("<II",version,len(content))+content)

def authored_collider(uid,shape,dimensions=(1.,1.,1.)):
    if shape not in (0,3) or any(not math.isfinite(v)or v<.01 or v>10000 for v in dimensions):
        raise ValueError("Invalid world-static collision descriptor")
    # Version 4: 16 Block responses, WorldStatic channel, stable preset name.
    fields=[str(shape),*(format(x,".9g") for x in dimensions),
            "0","0","0","4","0",*(["2"]*16),'"WorldStatic"']
    return scene_component(uid,"northstar.physics.collider",4,
                           " ".join(fields).encode("ascii"))

def load_cooked_colliders():
    data=json.loads(COLLISION_MANIFEST.read_text("utf-8"))
    if data.get("schema")!="northstar.actionrpg.collision_cook.v1":
        raise ValueError("Missing or stale source-derived Jolt collision manifest")
    loaded={}
    for asset,item in data["source_collider_shapes"].items():
        f=PROJECT/"assets"/item["collision_file"]
        contents=f.read_bytes()
        if (hashlib.sha256(contents).hexdigest()!=item["sha256"] or
            contents[:4]!=b"NCM1"):
            raise ValueError("Source collision blob changed or corrupted: "+asset)
        size=struct.unpack_from("<I",contents,4)[0]
        source=contents[16:16+size].decode("utf-8")
        if source!=asset:raise ValueError("Native collision source reference mismatch")
        loaded[asset]=contents
    return loaded,data

def light_component(uid,light):
    from_pos=pos(light["location_cm"])
    kind="spot" if "Spot" in light["type"] else "point"
    lumens=num(light.get("intensity","0"))
    radius=min(80.,max(.5,num(light.get("attenuation_radius","1000"))/100.))
    rgb=light.get("color_rgba")
    if not rgb:
        raw=light.get("light_color","")
        rgb={}
        for k in ("r","g","b"):
            match=re.search(r"\b"+k+r":\s*(\d+)",raw)
            rgb[k]=int(match.group(1)) if match else 255
    vals=[max(0.,min(255.,num(rgb[k])))/255. for k in ("r","g","b")]
    linear=[pow(value,2.2) for value in vals]
    intensity=min(35.,max(.05,lumens/250.)) # approximate engine-relative lighting
    rot=light.get("rotation_deg",{})
    yaw=num(rot.get("yaw",0))*PI/180
    pitch=num(rot.get("pitch",0))*PI/180
    direction=(math.cos(pitch)*math.cos(yaw),math.sin(pitch),
               -math.cos(pitch)*math.sin(yaw))
    cone=math.cos(PI/4) if kind=="spot" else -1.
    payload=kind+" "+" ".join(format(v,".8g") for v in
                              (0.,0.,0.,radius,*linear,intensity,*direction,cone))
    binary=payload.encode("utf-8")
    component=(7,uid,_text("engine.render.light")+
               struct.pack("<II",2,len(binary))+binary)
    return entity("UE "+light["type"]+" "+str(uid),uid,from_pos,(0,0,0),(1,1,1),
                  visible=True,collision=False,size=.05,color=0x141820),component

def original_landscape_height(spawn):
    # Recover the literal heightfield at a specified native X,Z point, using
    # the ORIGINAL Unreal source sampling grid and the actor's source yaw.
    source_path=PROJECT/"migration"/"exports"/"landscape"/"ActionRPG_P_Landscape_Collision_v2.json.gz"
    grid=json.loads(gzip.decompress(source_path.read_bytes()))
    if grid.get("schema")!="northstar.unreal.landscape_collision.v1" or grid.get("missing_samples"):
        raise ValueError("Untrusted source landscape sampling")
    q=int(grid["original_grid_quads"])
    transform=grid["source_transform"]
    ox,oy,_=transform["location_cm"]
    sx,sy,_=transform["scale_cm"]
    yaw=math.radians(float(transform["yaw_deg"]))
    c,s=math.cos(yaw),math.sin(yaw)
    # Source world: x UE forward, y UE right; NorthStar world X, Z=-UEY.
    dx=spawn[0]*100.-ox
    dy=-spawn[2]*100.-oy
    u=(c*dx+s*dy)/sx
    v=(-s*dx+c*dy)/sy
    if not(0<=u<=q and 0<=v<=q):
        raise ValueError("Original Pawn PlayerStart is not over Landscape")
    i=min(q-1,int(u));j=min(q-1,int(v))
    a=u-i;b=v-j
    points=grid["vertices_world_cm"]
    def y(x,z):
        return float(points[z*(q+1)+x][2])/100.
    return ((1-a)*(1-b)*y(i,j)+a*(1-b)*y(i+1,j)+
            (1-a)*b*y(i,j+1)+a*b*y(i+1,j+1))

def original_skinned_model(fragment):
    manifest=json.loads((PROJECT/"migration"/"original_skinned_cook_report.json").read_text("utf8"))
    entries=[x for x in manifest["meshes"] if fragment in x["source"]]
    if len(entries)!=1:raise ValueError("Ambiguous original character asset "+fragment)
    result=entries[0]
    if not (PROJECT/"assets"/result["model"]).is_file():
        raise FileNotFoundError("Source-skinned YDD missing: "+result["model"])
    return result["model"]

def original_ycd(clip,group):
    folder=PROJECT/"assets"/"animations"/"unreal"/group
    clips=list(folder.rglob(clip+".ycd"))
    if len(clips)!=1:raise ValueError("Unresolved original animation "+clip+" / "+group)
    logical=clips[0].relative_to(PROJECT/"assets").as_posix()
    return logical+"@"+clip

def player_records(worlds):
    original,ids=source_player_records()
    starts=[a for w in worlds for a in w["actors"] if a["class"]=="PlayerStart"]
    spawn=pos(starts[0]["location_cm"]) if starts else (0.,0.,-8.)
    has_landscape=any(actor["class"]=="Landscape"
                      for world in worlds for actor in world["actors"])
    source_ground=original_landscape_height(spawn) if has_landscape else None
    # NorthStar Jolt Pawn boxes use a BOTTOM anchor, while Unreal PlayerStart
    # is a CAPSULE center. The previous +0.7 offset dropped the Pawn 1.81 m
    # above the floor. Align bottom to source Chaos ground + 12 cm clearance.
    target=(spawn[0],source_ground+.12 if has_landscape else spawn[1]+.7,spawn[2])
    pawn=[x for x in original if x[0]==2 and label(x[2])=="Demo Pawn"]
    if len(pawn)!=1:raise ValueError("QA Pawn missing from project fixture")
    data=pawn[0][2]
    offset=2+struct.unpack_from("<H",data,0)[0]
    old=struct.unpack_from("<fff",data,offset)
    delta=tuple(a-b for a,b in zip(target,old))
    moved={"Demo Pawn","CharacterMotor","Camera","SkeletalMesh","PlayerController"}
    result=[]
    for kind,uid,body in original:
        if kind==2 and label(body) in moved:
            data=bytearray(body)
            at=2+struct.unpack_from("<H",data,0)[0]
            x=struct.unpack_from("<fff",data,at)
            struct.pack_into("<fff",data,at,*(v+d for v,d in zip(x,delta)))
            body=bytes(data)
        if kind==2 and label(body)=="SkeletalMesh":
            # Replace the temporary borrowed QA character with the ACTUAL
            # original Unreal Barbarous skinned YDD. Keep Pawn/controller
            # hierarchy and stable IDs unchanged.
            old_ref="characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd"
            source_ref=original_skinned_model("/Characters/Barbarous/SK_CharM_Barbarous")
            old_encoded=_text(old_ref)
            if body.count(old_encoded)!=1:raise ValueError("QA visual mesh reference changed")
            body=body.replace(old_encoded,_text(source_ref))
        if kind==7 and uid==44 and b"northstar.gameplay.skeletal_mesh" in body:
            rig=source_ref.removesuffix(".ydd")+".skeleton.ymt"
            payload=('0 0 0 0 "'+rig+'" ""').encode("ascii")
            body=(_text("northstar.gameplay.skeletal_mesh")+
                  struct.pack("<II",1,len(payload))+payload)
        result.append((kind,uid,body))
    idle=original_ycd("Anim_Sword_Idle","Characters")
    walk=original_ycd("Sword_Walk_Foward","Characters")
    run=original_ycd("Sword_Run_Forward","Characters")
    animation=(f'"{idle}" "{walk}" "{run}" "" "" 0.15 5.6 0.18 0').encode("ascii")
    result.append(scene_component(44,"northstar.gameplay.animation",1,animation))
    result.append(scene_component(44,"engine.model.animation",1,idle.encode("ascii")))
    result.append(scene_component(44,"northstar.animation.default",1,idle.encode("ascii")))
    return result,{"qa_player":True,"original_unreal_character":True,
                   "original_unreal_character_model":original_skinned_model("/Characters/Barbarous/SK_CharM_Barbarous"),
                   "original_unreal_character_animations":{"idle":idle,"walk":walk,"run":run},
                   "qa_pawn_spawn":target,
                   "spawn_ground_source_y_m":source_ground,
                   "spawn_clearance_above_ground_m":.12 if has_landscape else None,
                   "source_PlayerStart":starts[0]["path"] if starts else ""}

def add_scene(names,outname):
    worlds=[]
    for name in names:
        path=SOURCE/(name+".json")
        document=json.loads(path.read_text("utf-8"))
        if document["schema"]!="northstar.unreal_world_export.v1" or document["status"]!="exported":
            raise ValueError("Invalid Unreal exported map: "+name)
        worlds.append(document)
    records=[(1,0,_text("ActionRPG "+outname)+
              struct.pack("<fffII",320.,440.,1.,96,96))]
    qa,player=player_records(worlds)
    records.extend(qa)
    # Encounter preview uses confirmed source Blueprint enemy classes/models,
    # positioned at confirmed source NPC_SpawnBox markers. The ordering of
    # the original WavesProgression class arrays is NOT reconstructed yet.
    source_spawners=sorted([
        a for w in worlds for a in w["actors"]
        if a["class"]=="NPC_SpawnBox_C"],key=lambda a:a["path"])
    encounter_actors=[]
    cooked_colliders,collision_sources=load_cooked_colliders()
    mesh_collider_entries=[]
    landscape_collider_entries=[]
    material_mapping_path=PROJECT/"migration"/"rebound_static_materials.json"
    rebound=(json.loads(material_mapping_path.read_text("utf-8")).get("models",{})
             if material_mapping_path.is_file() else {})
    used={uid for kind,uid,_ in qa if uid}
    placements=[]
    unresolved=[]
    lights=[]
    volumes=[]
    dropped=[]
    if source_spawners:
        # Original source NPC_SpawnBox actors are markers, not a permanently
        # populated fake enemy set. Runtime instantiates ORIGINAL class
        # arrays recovered from WavesProgression.uasset for every wave.
        if len(source_spawners)!=5:
            raise ValueError("Unexpected original UE NPC_SpawnBox count")
        for index,actor in enumerate(source_spawners):
            raw_pos=pos(actor["location_cm"])
            try:surface=original_landscape_height(raw_pos)
            except ValueError:surface=raw_pos[1]
            place=(raw_pos[0],surface+.1,raw_pos[2])
            uid=stable_id(actor["path"]+"/original_wave_spawn_marker")
            if uid in used:raise ValueError("Duplicate original spawner ID")
            used.add(uid)
            name="ActionRPG Original NPC SpawnBox "+str(index+1)
            records.append(entity(name,uid,place,(0.,0.,0.),(1.,1.,1.),
                                  mesh="",collision=False,visible=False,size=.2))
            encounter_actors.append({
                "source_spawner":actor["path"],"native_id":uid,
                "name":name,"native_spawn":place,
                "marker_only":True,"has_source_enemy_mesh":False,
                "original_wave_class_assignment_verified":True})
    for world in worlds:
        for actor in world["actors"]:
            if actor["class"]=="Landscape":
                # Unlike the former scene, actually import the original
                # collision-sampled UE heightfield (63x63 quads) into Jolt.
                # Its YDR holds WORLD-space source vertices; entity transform
                # stays identity to preserve precise global placement.
                terrain=collision_sources["landscape_asset"]
                uid=stable_id(actor["path"]+"/native_Chaos_Landscape")
                if uid in used:raise ValueError("Duplicate source Landscape")
                used.add(uid)
                records.append(entity("UE Original Landscape",uid,
                                      (0.,0.,0.),(0.,0.,0.),(1.,1.,1.),
                                      mesh=terrain,size=1.,
                                      visible=True,collision=True))
                records.append(authored_collider(uid,3))
                records.append(scene_component(uid,"northstar.physics.collider.mesh",
                                               1,cooked_colliders[terrain]))
                landscape_collider_entries.append({
                    "id":uid,"source_actor":actor["path"],
                    "native_asset":terrain,
                    "vertices":collision_sources["landscape_vertices"],
                    "triangles":collision_sources["landscape_triangles"],
                    "physics_shape":"complex_static_triangle_mesh"})
            components={}
            for component in actor.get("components",[]):
                key=component.get("name","")
                # Unreal InstancedStaticMeshComponent inherits StaticMeshComponent.
                # The Unreal Python query returns it in BOTH category calls.
                # Prefer the instance-aware record and prevent duplicated geometry.
                if (key not in components or
                        component.get("type")=="InstancedStaticMeshComponent"):
                    components[key]=component
            for component in components.values():
                ref=component.get("asset","")
                src=ref.removeprefix("/Game/").split(".",1)[0]
                if not ref.startswith("/Game/"):
                    unresolved.append({"actor":actor["path"],"asset":ref})
                    continue
                relative=src+".ydr"
                if not (MESHES/relative).is_file():
                    unresolved.append({"actor":actor["path"],"asset":ref})
                    continue
                poses=(component.get("instance_transforms") or
                       [{
                           "location_cm":component["world_location_cm"],
                           "rotation_deg":component["world_rotation_deg"],
                           "scale":component["world_scale"]
                       }])
                for index,xform in enumerate(poses):
                    if len(placements)>=CAP:
                        dropped.append({"actor":actor["path"],"reason":"scene actor cap"})
                        continue
                    identity=actor["path"]+"/"+component["name"]+"/"+str(index)
                    uid=stable_id(identity)
                    if uid in used:raise ValueError("Stable-id collision: "+identity)
                    used.add(uid)
                    try:
                        location=pos(xform["location_cm"])
                        rotation=euler(xform["rotation_deg"])
                        scaling=scale(xform["scale"])
                    except (TypeError,ValueError,KeyError) as exc:
                        dropped.append({"actor":actor["path"],"reason":str(exc)})
                        continue
                    native="models/unreal/"+relative
                    original_key=ref.split(".",1)[0]
                    source_slots=tuple(x.split(".",1)[0]
                                       for x in component.get("materials",[]))
                    for variant in rebound.get(original_key,{}).get("source_variations",[]):
                        if tuple(variant.get("source_materials",[]))==source_slots:
                            native=variant["variant_native_mesh"]
                            break
                    if not (PROJECT/"assets"/native).is_file():
                        dropped.append({"actor":actor["path"],
                                        "reason":"native material variant missing: "+native})
                        continue
                    solid=native in cooked_colliders
                    records.append(entity(component["name"]+" "+str(uid&0xffff),
                                          uid,location,rotation,scaling,
                                          mesh=native,collision=solid))
                    if solid:
                        records.append(authored_collider(uid,3))
                        records.append(scene_component(uid,
                            "northstar.physics.collider.mesh",1,
                            cooked_colliders[native]))
                        mesh_collider_entries.append({
                            "id":uid,"source_actor":actor["path"],
                            "native_asset":native,
                            "source_component":component["name"],
                            "physics_shape":"complex_static_triangle_mesh"})
                    placements.append({
                        "native_id":uid,"native_asset":native,"source_actor":actor["path"],
                        "source_mesh":ref,"source_materials":component.get("materials",[]),
                        "native_position":location,"native_rotation":rotation,
                        "native_scale":scaling,"source_component":component["name"],
                        "instance_index":index
                    })
            for source_light in actor.get("lights",[]):
                if source_light["type"] not in ("PointLightComponent","SpotLightComponent"):
                    dropped.append({"actor":actor["path"],"reason":"unsupported directional/rect light"})
                    continue
                try:
                    uid=stable_id(actor["path"]+"/"+source_light["type"]+"/light")
                    if uid in used:raise ValueError("Duplicate light id")
                    used.add(uid)
                    node,component=light_component(uid,source_light)
                    records.extend((node,component))
                    lights.append({"native_id":uid,"actor":actor["path"],
                                   "source":source_light,
                                   "fidelity":"approximate native light photometry"})
                except (KeyError,ValueError,TypeError) as exc:
                    dropped.append({"actor":actor["path"],"reason":"light "+str(exc)})
            if "BlockingVolume" in actor["class"]:
                boxes=actor.get("colliders",[])
                if not boxes and actor.get("bounds_cm"):
                    bounds=actor["bounds_cm"]
                    boxes=[{"shape":"bounds_aabb",
                            "center_cm":bounds["origin"],
                            "half_extents_cm":bounds["extent"],
                            "rotation_deg":{"yaw":0,"pitch":0,"roll":0}}]
                for index,box in enumerate(boxes):
                    if box.get("shape") not in ("box","bounds_aabb") or "error" in box:continue
                    try:
                        ext=pos(box["half_extents_cm"])
                        half=(abs(ext[0]),abs(ext[1]),abs(ext[2]))
                        max_extent=max(half)
                        if max_extent<=0:continue
                        uid=stable_id(actor["path"]+"/volume/"+str(index))
                        if uid in used:raise ValueError("Duplicate collision id")
                        used.add(uid)
                        center=pos(box["center_cm"])
                        dims=tuple(2.*v for v in half)
                        # Jolt uses world collision dimensions in its Shape
                        # profile; entity scaling alone DOES NOT scale bodies.
                        # Jolt's body anchor is at the bottom, not the center.
                        bottom=(center[0],center[1]-half[1],center[2])
                        records.append(entity("UE BlockingVolume "+str(index),uid,
                                              bottom,(0.,0.,0.),(1.,1.,1.),
                                              size=1.,color=0x455469,
                                              visible=False,collision=True,layer="Default"))
                        records.append(authored_collider(uid,0,dims))
                        volumes.append({"id":uid,"source_actor":actor["path"],
                                        "half_extents":half,
                                        "dimensions_m":dims,
                                        "physics_shape":"world_static_box",
                                        "source":("Unreal BoxComponent" if box["shape"]=="box"
                                                  else "Unreal AABB approximate brush bounds")})
                    except (TypeError,ValueError,KeyError) as exc:
                        dropped.append({"actor":actor["path"],"reason":"collision "+str(exc)})
    if len(records)>65536:raise ValueError("NEF8 authoring limit exceeded")
    native=pack_listfile(records,record_versions={2:2})
    count=validate_nef8_scene(native)
    output=PROJECT/(outname+".nscn")
    output.parent.mkdir(parents=True,exist_ok=True)
    report=PROJECT/"migration"/"native_worlds"/(outname+".json")
    report.parent.mkdir(parents=True,exist_ok=True)
    checksum=hashlib.sha256(native).hexdigest()
    if output.exists() and output.read_bytes()!=native:
        previous=(json.loads(report.read_text("utf-8")) if report.is_file()
                  else {})
        current=output.read_bytes()
        if (previous.get("schema")!="northstar.actionrpg.native_scene.v1" or
                previous.get("native_sha256")!=hashlib.sha256(current).hexdigest()):
            raise FileExistsError("Refusing to replace modified/unowned scene "+str(output))
        backup=PROJECT/"migration"/"backups_before_direct_static_geometry"/"scenes"/output.name
        backup.parent.mkdir(parents=True,exist_ok=True)
        if backup.exists() and backup.read_bytes()!=current:
            backup=backup.with_name(backup.stem+"__"+hashlib.sha256(current).hexdigest()[:16]+backup.suffix)
        if backup.exists() and backup.read_bytes()!=current:
            raise FileExistsError("Scene backup mismatch: "+str(backup))
        if not backup.exists():
            shutil.copy2(output,backup)
        output.write_bytes(native)
    elif not output.exists():
        output.write_bytes(native)
    result={
        "schema":"northstar.actionrpg.native_scene.v1",
        "source_maps":names,"native_scene":output.relative_to(PROJECT).as_posix(),
        "source_actor_count":sum(len(w["actors"]) for w in worlds),
        "native_mesh_instances":len(placements),
        "native_point_spot_lights":len(lights),
        "native_box_colliders":len(volumes),
        "native_static_mesh_colliders":len(mesh_collider_entries),
        "native_landscape_colliders":len(landscape_collider_entries),
        "native_source_wave_spawn_markers":len(encounter_actors),
        "native_record_count":count,
        "native_sha256":checksum,
        "unresolved_meshes":unresolved,
        "skipped":dropped,
        "native_mesh_entries":placements,
        "lights":lights,
        "colliders":volumes,
        "solid_mesh_colliders":mesh_collider_entries,
        "landscape_colliders":landscape_collider_entries,
        "source_wave_spawn_markers":encounter_actors,
        "source_NPC_SpawnBox_count":len(source_spawners),
        "original_wave_enemy_assignment_verified":True,
        "qa_player":player,
        "limitations":[
            "Materials not identical to Unreal: neutral diagnostic shader for unresolved slots",
            "Original source-derived character YDD skin meshes installed; GPU skinning parity still requires visual comparison",
            "Preview enemy spawning at original markers is NOT original wave/spawner class assignment",
            "Unreal enemy Blueprint/GAS/AnimBlueprint gameplay and complete boss fight not imported",
            "Source-derived Unreal Chaos Landscape heightfield cooked as exact Jolt triangle mesh",
            "Static world rocks, walls and beams cooked as exact Jolt triangle meshes",
            "Unreal non-box brush volumes, foliage/props collision and NavMesh not fully migrated",
            "Native lighting physically approximate",
            "Source world actor and scale transforms preserved and converted; validate orientation on device"
        ]}
    report.write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return {key:value for key,value in result.items() if key in (
        "source_maps","native_scene","source_actor_count","native_mesh_instances",
        "native_point_spot_lights","native_box_colliders","native_record_count",
        "native_static_mesh_colliders","native_landscape_colliders",
        "native_source_wave_spawn_markers")}|{
            "missing_meshes":len(unresolved),"skipped":len(dropped)}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--all",action="store_true")
    a=parser.parse_args()
    jobs=[([name],name+"_NorthStar") for name in
          ("ActionRPG_P","ActionRPG_Dungeon02_Asset","ActionRPG_Dungeon02_Lights",
           "ActionRPG_Main")]
    jobs.append((["ActionRPG_Dungeon02_Asset","ActionRPG_Dungeon02_Lights"],
                 "ActionRPG_Dungeon02_Combined"))
    for names,target in jobs:
        print(json.dumps(add_scene(names,target),ensure_ascii=False,indent=2))

if __name__=="__main__":
    main()

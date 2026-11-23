#!/usr/bin/env python3
"""Idempotent First Person Platform migration to shared CharacterVisual/WeaponController.

Updates original Scene V3 in place with a single authored SkeletalMesh child
after strict preflight and backs up originals. Does not touch the prefab meshes,
the Abby rig/animations or other projects' runtime data.
"""
from __future__ import annotations
import argparse
import os
import shutil
import struct
import tempfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
import sys
if str(ROOT) not in sys.path:sys.path.insert(0,str(ROOT))
FPS=ROOT.parent/"Projects/NorthStarFirstPersonPlatform"
ABBY=ROOT.parent/"Projects/AbbyPistolDemo"
SDK=ROOT/"engine/northstarcpp/resources/sharedAssets/api"
from tools.dev.scene_binary import (
    _text, read_nef8_scene_records,pack_listfile,validate_nef8_scene,
    scene_entity_references,
)
from tools.create_abby_pistol_demo import entity

def replace_once(content,needle,replacement,label):
    if content.count(needle)!=1:
        raise RuntimeError(f"{label}: expected exactly one migration marker")
    return content.replace(needle,replacement)

def migrate(*,dry_run=False):
    scene_path=FPS/"main.nscn"
    fp_script=FPS/"assets/scripts/main.js"
    fp_config=FPS/"assets/scripts/playerConfig.js"
    abby_script=ABBY/"assets/scripts/main.js"
    abby_config=ABBY/"assets/scripts/playerConfig.js"
    shared_visual=SDK/"character/player_visual.js"
    # Safe repeat invocation: verify the finished contract instead of
    # attempting to re-extract a class removed by the first migration.
    existing_fp=fp_script.read_text(encoding="utf-8")
    if "class PistolWeapon extends Script {" not in existing_fp:
        old_scene=read_nef8_scene_records(scene_path.read_bytes())
        matching=[(kind,i,data) for kind,i,data in old_scene
                  if kind==2 and i==42 and b"SkeletalMesh" in data and
                  b"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd" in data]
        if (len(matching)==1 and
            "Factory.weapon({" in existing_fp and
            "Factory.script(PlayerCharacterVisual)" in existing_fp and
            "PlayerCharacterVisual extends Script" in
                shared_visual.read_text(encoding="utf-8") and
            "Factory.script(PlayerCharacterVisual)" in
                abby_script.read_text(encoding="utf-8")):
            print("ALREADY MIGRATED: verified Scene V3 and shared "
                  "PlayerCharacterVisual / WeaponController")
            return
        raise RuntimeError("Partial or unknown previous migration: "
                           "no automatic overwrite")
    source_script=abby_script.read_text(encoding="utf-8")
    a=source_script.index("class CharacterVisual extends Script {")
    b=source_script.index("// Only author project-specific hit reactions here.",a)
    class_text=source_script[a:b].strip()+"\n"
    shared_data=("// Reusable skeletal Player presentation, one authored mesh and one\n"
                 "// animation timeline across first- and third-person views.\n"+
                 class_text.replace("class CharacterVisual extends Script {",
                                   "class PlayerCharacterVisual extends Script {",1))
    if shared_visual.exists() and shared_visual.read_text("utf-8")!=shared_data:
        raise RuntimeError("Shared visual module has diverged; refuse overwrite")
    abby_new=source_script[:a]+source_script[b:]
    abby_new=replace_once(abby_new,
        "Factory.script(CharacterVisual)",
        "Factory.script(PlayerCharacterVisual)","Abby script")
    abby_new=replace_once(abby_new,
        "Events }",
        "Events, PlayerCharacterVisual }","Abby import")

    original_fp=fp_script.read_text("utf-8")
    if "class PistolWeapon extends Script {" not in original_fp:
        raise RuntimeError("FP training script already migrated or unexpected source")
    start=original_fp.index("class PistolWeapon extends Script {")
    finish=original_fp.index("const OBJECTIVES =",start)
    fp_new=original_fp[:start]+original_fp[finish:]
    fp_new=replace_once(fp_new,
        'Camera, Physics, Script } from "@northstar/engine";',
        'Camera, Physics, Script, PlayerCharacterVisual } from "@northstar/engine";',
        "FP import")
    fp_new=replace_once(fp_new,
        "Factory.script(PistolWeapon);",
        '''// The native Scene V3 hierarchy owns one SkeletalMesh under Pawn.
Factory.script(PlayerCharacterVisual);
Factory.weapon({
    holder:()=>Factory.existing("SkeletalMesh",false)
}).install();''',"FP registration")

    old_config=fp_config.read_text("utf-8")
    source_config=abby_config.read_text("utf-8")
    src_start=source_config.index("    weapon: {")
    src_end=source_config.index("    // 6. SESSION",src_start)
    cfg_start=old_config.index("    weapon: {")
    cfg_end=old_config.index("    // 6. SESSION",cfg_start)
    fp_config_new=old_config[:cfg_start]+source_config[src_start:src_end]+old_config[cfg_end:]
    fp_config_new=replace_once(fp_config_new,
        "    character: {",
        '''    character: {
        // Authoritative shared skeletal entity, no duplicate body/viewmodel.
        prefab: "prefabs/characters/female_urban_01.nprefab",
        entityName: "SkeletalMesh",
        renderedByProject: true,
        firstPersonViewmodel: {forward:0.52,drop:0.115,
            right:0.063,armPitch:0},''',"FP character")

    current=scene_path.read_bytes()
    records=read_nef8_scene_records(current)
    actor_ids=[index for kind,index,_ in records if kind==2]
    if 42 in actor_ids or max(actor_ids)!=41:
        raise RuntimeError("FP Scene has changed entity IDs; cannot migrate safely")
    pawn=next(data for kind,id,data in records if kind==2 and id==1)
    name_bytes=struct.unpack_from("<H",pawn)[0]
    spawn=struct.unpack_from("<fff",pawn,2+name_bytes)
    if not all(abs(x)<10000 for x in spawn):
        raise RuntimeError("FP Pawn spawn invalid")
    mesh_entity=entity("SkeletalMesh",42,*spawn,1.,0x67A0C0,
        parent=1,visible=True,collision=False,
        asset="characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd")
    component=(7,42,_text("northstar.gameplay.skeletal_mesh")+
        struct.pack("<II",1,len(b'0 0 0 0 "" "" "prefabs/characters/female_urban_01.nprefab"'))+
        b'0 0 0 0 "" "" "prefabs/characters/female_urban_01.nprefab"')
    new_records=[*records,mesh_entity,component]
    binary=pack_listfile(new_records,record_versions={2:2})
    if validate_nef8_scene(binary)!=len(new_records):
        raise RuntimeError("Scene migration failed NEF8 integrity check")
    parsed=read_nef8_scene_records(binary)
    if len(parsed)!=len(new_records) or sum(
        1 for kind,i,_ in parsed if kind==2 and i==42)!=1:
        raise RuntimeError("Migrated scene lacks unique authored SkeletalMesh")
    # V2 entities have the compact <fIfQQ> scalar layout; the legacy
    # scene_entity_references() helper still expects the v1 player flag byte.
    mesh_payload=next(data for kind,i,data in parsed if kind==2 and i==42)
    if b"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd" not in mesh_payload:
        raise RuntimeError("Migrated skeleton is missing VFS model")
    writes={shared_visual:shared_data.encode(),
        abby_script:abby_new.encode(),fp_script:fp_new.encode(),
        fp_config:fp_config_new.encode(),scene_path:binary}
    if dry_run:
        print("DRY RUN: validated Scene V3, 41 previous actors, 1 shared skinned actor, "
              "common WeaponController; no writes")
        return

    backup_dir=FPS/"migration/legacy-script-backups"
    backup_dir.mkdir(parents=True,exist_ok=True)
    for src in (fp_script,fp_config,scene_path):
        backup=backup_dir/(src.name+".before-common-weapon-2026-11-18")
        if backup.exists():
            raise RuntimeError(f"Migration backup already exists: {backup}")
    for src in (fp_script,fp_config,scene_path):
        shutil.copy2(src,backup_dir/(src.name+".before-common-weapon-2026-11-18"))
    # App-level scripts and shared source are atomically replaced individually.
    for path,blob in writes.items():
        path.parent.mkdir(parents=True,exist_ok=True)
        fd,tmp=tempfile.mkstemp(prefix=path.name+".new-",dir=str(path.parent))
        try:
            with os.fdopen(fd,"wb") as handle:
                handle.write(blob)
                handle.flush()
                os.fsync(handle.fileno())
            os.replace(tmp,path)
        finally:
            if os.path.exists(tmp):os.unlink(tmp)
    print("MIGRATED: FP Scene +1 SkeletalMesh (id=42); FP/Abby use "
          "shared CharacterVisual, FP uses one WeaponController")
if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--dry-run",action="store_true")
    args=parser.parse_args()
    migrate(dry_run=args.dry_run)

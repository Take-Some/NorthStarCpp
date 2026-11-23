#!/usr/bin/env python3
"""Install only verified original-motion YCD into NorthStar character assets.

Input: JSON joint tracks from a verified ICE decoder. No raw ICE is installed
in VFS and no guessed, retargeted or bind-pose data is generated.
"""
import argparse
import hashlib
import json
import os
import struct
import zlib
from blake3 import blake3
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/"tools"))
from native_decoded_tracks_to_ycd import build
RAW=ROOT/"out/tlou2_native"
ASSETS=ROOT/"engine/northstarcpp/resources/sharedAssets/characters"
ROLES={"idle","walk","run","sprint","jump","fall","crouch_idle",
       "land_soft","land_medium","land_hard","reload","aim_idle","fire"}

def prepare(folder):
    files=sorted(folder.rglob("*.json")) if folder.is_dir() else []
    if not files:
        raise RuntimeError("No verified ICE decoded joint tracks; real ICE decoder required")
    outputs={}
    for manifest in files:
        obj=json.loads(manifest.read_text("utf8"))
        name=obj.get("character")
        role=obj.get("role")
        if name not in ("ellie","isaac") or role not in ROLES:
            raise ValueError("Invalid character or animation state in "+str(manifest))
        src=Path(obj.get("source_file",""))
        if not src.is_file() or not src.resolve().is_relative_to(RAW.resolve()):
            raise ValueError("Source must be preserved original ICE/STM under out/tlou2_native")
        rig=ASSETS/name/"models"/(name+".ymt")
        logical=f"characters/{name}/animations/{role}.ycd"
        if (obj.get("logical_path")!=logical or
            obj.get("skeleton_reference")!=f"characters/{name}/models/{name}.ymt" or
            Path(obj.get("skeleton_ymt","")).resolve()!=rig.resolve() or
            obj.get("clips",[{}])[0].get("name")!=role):
            raise ValueError("Character/YCD/rig binding mismatch in "+str(manifest))
        data,info=build(obj)  # source+rig SHA256, per-frame TRS, verified decoder
        if (name,role) in outputs:raise ValueError("Duplicate YCD state")
        outputs[name,role]=(data,info)
    return outputs

def _ycd_metadata(data:bytes)->dict:
    # Verify the original runtime file before deciding that it may be backed up.
    if len(data)<64 or data[:4]!=b"NEF8" or data[4]!=2:
        raise ValueError("Not a valid existing YCD")
    zipped,plain=struct.unpack_from("<QQ",data,16)
    if not (0<zipped<=len(data)-64 and 0<plain<=64*1024*1024):
        raise ValueError("Invalid YCD size")
    unpacked=zlib.decompress(data[-zipped:],-15)
    if len(unpacked)!=plain or blake3(unpacked).digest()!=data[32:64]:
        raise ValueError("Existing YCD has bad checksum")
    return json.loads(data[64:-zipped].decode("utf8"))

def execute(outputs,apply):
    """Preflight all replacements, never overwrite unidentified/modified data.

    A verified original YCD may replace a previous NorthStar-authored fallback.
    Previous assets are backed up outside sharedAssets before atomic replace.
    """
    staged=[]
    manifest_updates=[]
    for (name,role),(data,info) in sorted(outputs.items()):
        target=ASSETS/name/"animations"/(role+".ycd")
        meta=_ycd_metadata(data)
        if (meta.get("logical_path")!=f"characters/{name}/animations/{role}.ycd"
            or meta.get("source_format") not in ("ICE","ANIMMAGICSTR")
            or not meta.get("source_ice_sha256")):
            raise ValueError("Not a source-verified native YCD: "+str(target))
        previous=target.read_bytes() if target.exists() else None
        if previous is not None and previous!=data:
            old=_ycd_metadata(previous)
            if (old.get("logical_path")!=meta["logical_path"] or
                not str(old.get("source_format","")).startswith("northstar.authored.")):
                raise FileExistsError("Refusing to overwrite non-fallback YCD: "+str(target))
        staged.append((name,role,target,data,previous))
        print("VERIFIED",name,role,info["joint_tracks"],
              "bones",info["frames"],"frames",flush=True)

    # Validate ALL animation catalog edits before touching a single asset.
    for name in ("ellie","isaac"):
        roles=sorted(role for n,role in outputs if n==name)
        if not roles:continue
        catalog=ASSETS/name/"animations/animations.xml"
        tree=ET.parse(catalog)
        root=tree.getroot()
        for role in roles:
            found=[e for e in root.findall("Animation") if e.get("name")==role]
            if found:
                if len(found)!=1 or found[0].get("source")!=role+".ycd":
                    raise ValueError("Conflicting YCD role "+role)
            else:
                ET.SubElement(root,"Animation",name=role,
                              source=role+".ycd",clip=role)
        ET.indent(tree,space="  ")
        manifest_updates.append((catalog,tree))
    if not apply:return

    # A copied original is required before any runtime asset gets overwritten.
    for name,role,path,data,previous in staged:
        if previous is None or previous==data:continue
        archive=RAW/"authored_backup_before_original"/name/(role+".ycd")
        archive.parent.mkdir(parents=True,exist_ok=True)
        if archive.exists() and archive.read_bytes()!=previous:
            raise FileExistsError("Backup collision: "+str(archive))
        if not archive.exists():
            backup_temp=archive.with_suffix(".ycd.partial")
            backup_temp.write_bytes(previous)
            if backup_temp.read_bytes()!=previous:raise IOError("Backup staging differs")
            os.replace(backup_temp,archive)

    staged_files=[]
    try:
        for _,_,path,data,previous in staged:
            if data==previous:continue
            partial=path.with_suffix(".ycd.partial")
            partial.write_bytes(data)
            if partial.read_bytes()!=data:
                raise IOError("Staging native YCD differs")
            staged_files.append((partial,path))
        for catalog,tree in manifest_updates:
            partial=catalog.with_suffix(".xml.partial")
            tree.write(partial,encoding="utf8",xml_declaration=True)
            ET.parse(partial)
            staged_files.append((partial,catalog))
        for partial,path in staged_files:
            os.replace(partial,path)
    finally:
        for partial,_ in staged_files:partial.unlink(missing_ok=True)
    print("INSTALLED",len(outputs),"verified native-motion YCD clips")

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--input",type=Path,default=RAW/"decoded")
    ap.add_argument("--apply",action="store_true")
    args=ap.parse_args()
    try:execute(prepare(args.input),args.apply)
    except (ValueError,OSError,KeyError,RuntimeError) as e:
        print("CONVERSION BLOCKED:",e,file=sys.stderr)
        return 2
    return 0
if __name__=="__main__":raise SystemExit(main())

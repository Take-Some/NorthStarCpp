#!/usr/bin/env python3
"""Read-only sharedAssets VFS graph audit: XML, prefabs, SDK modules, YCD and NSP."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import shlex
import struct
import sys
import xml.etree.ElementTree as ET
import zlib
from blake3 import blake3

REPO=Path(__file__).resolve().parents[2]
ROOT=REPO/"engine/northstarcpp/resources/sharedAssets"
sys.path.insert(0,str(REPO/"tools"))
from pack_nsp import inventory

def audit():
    counts=Counter()
    errors=[]
    warnings=[]
    def require(logical):
        if (not isinstance(logical,str) or
            not re.fullmatch(r"[A-Za-z0-9_./-]{1,512}",logical) or
            logical.startswith("/") or ".." in logical or "//" in logical):
            errors.append("Unsafe VFS path: "+repr(logical))
            return None
        path=ROOT/logical
        if not path.is_file():
            errors.append("Missing VFS resource: "+logical)
            return None
        return path

    cache={}
    def catalog(name,stack=()):
        if name in stack or len(stack)>=12:
            errors.append("Cyclic/deep animation include: "+name)
            return {}
        if name in cache:return cache[name]
        path=require(name)
        if path is None:return {}
        try:root=ET.parse(path).getroot()
        except ET.ParseError as exc:
            errors.append(f"Invalid animation XML {name}: {exc}")
            return {}
        if root.tag!="AnimationLibrary" or root.get("version")!="1":
            errors.append("Unsupported AnimationLibrary: "+name)
            return {}
        entries={}
        seen=set()
        for node in root:
            if node.tag=="Include":
                entries.update(catalog(node.get("src",""),(*stack,name)))
                counts["includes"]+=1
            elif node.tag=="Animation":
                key=node.get("name","")
                src=node.get("source","")
                clip=node.get("clip","")
                if not key or key in seen or not clip or not src.endswith(".ycd"):
                    errors.append("Duplicate/invalid clip in "+name+": "+key)
                    continue
                seen.add(key)
                dest=(src if src.startswith(("animations/","characters/"))
                      else name.rsplit("/",1)[0]+"/"+src)
                require(dest)
                entries[key]=(dest,clip)
                counts["animation_bindings"]+=1
            else:errors.append("Unexpected catalog tag in "+name+": "+node.tag)
        counts["animation_catalogs"]+=1
        cache[name]=entries
        return entries

    sdk=require("api/manifest.json")
    if sdk:
        modules=json.loads(sdk.read_text(encoding="utf8")).get("modules",[])
        if not isinstance(modules,list) or len(modules)!=len(set(modules)):
            errors.append("Duplicate or invalid SDK module list")
        else:
            for module in modules:require("api/"+module)
            if not modules or modules[0]!="core/prologue.js" or modules[-1]!="core/sdk.js":
                errors.append("SDK load order is invalid")
            counts["sdk_modules"]=len(modules)

    for path in (ROOT/"characters").glob("*/character.xml"):
        slug=path.parent.name
        try:doc=ET.parse(path).getroot()
        except ET.ParseError as exc:
            errors.append(f"Bad character XML {slug}: {exc}")
            continue
        expected=f"prefabs/characters/{slug}.nprefab"
        if doc.tag!="Character" or doc.get("prefab")!=expected:
            errors.append("Character/prefab mismatch: "+slug)
        prefab=require(expected)
        resources=doc.find("Resources")
        if resources is None:
            errors.append("Missing character resources: "+slug)
            continue
        for attr,suffix in [("model",".ydd"),("skeleton",".ymt"),("material",".ymat"),("textures",".ytd")]:
            logical=resources.get(attr,"")
            if not logical.startswith(f"characters/{slug}/") or not logical.endswith(suffix):
                errors.append(f"Invalid {slug} {attr}: {logical}")
            require(logical)
        if prefab and resources.get("model","") not in prefab.read_text(encoding="utf8"):
            errors.append("Prefab mesh mismatch: "+slug)
        clips=catalog(resources.get("animationLibrary",""))
        states=doc.find("States")
        for state,clip in (states.attrib if states is not None else {}).items():
            if clip not in clips:errors.append(f"Missing {slug} state {state}: {clip}")
            counts["character_states"]+=1
        counts["characters"]+=1

    for path in ROOT.rglob("animations.xml"):
        catalog(path.relative_to(ROOT).as_posix())
    for path in (ROOT/"prefabs").rglob("*.nprefab"):
        for line in path.read_text(encoding="utf8").splitlines():
            if line.startswith("entity "):
                try:tokens=shlex.split(line)
                except ValueError:
                    errors.append("Invalid prefab entity: "+str(path))
                    continue
                if len(tokens)<8:errors.append("Short prefab entity: "+str(path))
                elif tokens[7]:require(tokens[7])
                counts["prefab_entities"]+=1
        counts["prefabs"]+=1

    for path in ROOT.rglob("*.ycd"):
        logical=path.relative_to(ROOT).as_posix()
        data=path.read_bytes()
        if len(data)<64 or data[:4]!=b"NEF8":
            errors.append("Bad YCD NEF8 header: "+logical)
            continue
        size,plain=struct.unpack_from("<QQ",data,16)
        if not (0<size<=len(data)-64 and 0<plain<=64*1024*1024):
            errors.append("Bad YCD compressed extent: "+logical)
            continue
        try:body=zlib.decompress(data[-size:],-15)
        except zlib.error:
            errors.append("YCD decompression error: "+logical)
            continue
        if len(body)!=plain:
            errors.append("YCD uncompressed size mismatch: "+logical)
            continue
        # NEF8 codec 5 embeds metadata where codec 6 stores BLAKE3.
        if data[5]==6:
            if blake3(body).digest()!=data[32:64]:
                errors.append("YCD BLAKE3 mismatch: "+logical)
                continue
            counts["ycd_blake3_verified"]+=1
        elif data[5]==5:
            counts["legacy_ycd_decompressed"]+=1
        else:
            errors.append("Unsupported YCD codec version: "+logical)
            continue
        counts["ycd_verified"]+=1

    # Project overlays are valid, but theme-specific UI is not portable.
    project_root=REPO/"Projects/KaylaNightCity/assets"
    project_bound=set()
    for nui in (ROOT/"ui").glob("*.nui"):
        logical=nui.relative_to(ROOT).as_posix()
        try:ui=ET.parse(nui).getroot()
        except ET.ParseError as exc:
            errors.append(f"Malformed UI XML {logical}: {exc}")
            continue
        if ui.tag!="NorthStarUI" or ui.get("version")!="3":
            errors.append("Unsupported NUI asset: "+logical)
            continue
        peer=project_root/logical
        if peer.is_file() and peer.read_bytes()==nui.read_bytes():
            counts["identical_project_ui_overlays"]+=1
        for prop in ui.iter("Property"):
            if prop.get("name") not in ("source","ui_shader_hlsl","ui_shader_spirv"):
                continue
            value=prop.get("value","").split("@",1)[0]
            if value.startswith(("textures/","shaders/")) and not (ROOT/value).is_file():
                if peer.is_file() and (project_root/value).is_file():
                    counts["ui_project_only_references"]+=1
                    project_bound.add(logical)
                else:
                    warnings.append(f"UI requires overlay: {logical} -> {value}")
        counts["ui_documents"]+=1
    if project_bound:
        warnings.append(f"{len(project_bound)} shared UI documents depend on KaylaNightCity-only resources")
        counts["ui_project_bound_documents"]=len(project_bound)

    for rig in (ROOT/"vehicles").glob("*.nvehicle"):
        try:doc=ET.parse(rig).getroot()
        except ET.ParseError as exc:
            errors.append(f"Malformed vehicle rig {rig.name}: {exc}")
            continue
        visual=doc.find("Visual")
        if visual is None:
            errors.append("Vehicle missing Visual: "+rig.name)
        else:
            for attr in ("mesh","wheel_mesh"):
                require(visual.get(attr,""))
        counts["vehicle_rigs"]+=1

    packed=inventory(ROOT)
    counts["nsp_eligible"]=len(packed)
    counts["nsp_bytes"]=sum(size for _,_,size,_ in packed)
    leaks=[p.relative_to(ROOT).as_posix() for p in ROOT.rglob("*")
           if p.is_file() and (".bak-" in p.name or p.suffix.lower() in {".pak",".vram",".iceanim"})]
    if leaks:errors.append("Raw source or backups inside VFS: "+str(leaks[:10]))
    return {"schema":"northstar.shared_assets.graph.v1",
            "counts":dict(sorted(counts.items())),"errors":errors,"warnings":warnings}

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--report",type=Path)
    args=p.parse_args()
    result=audit()
    if args.report:
        args.report.parent.mkdir(parents=True,exist_ok=True)
        args.report.write_text(json.dumps(result,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    print(json.dumps(result,indent=2,ensure_ascii=False))
    return bool(result["errors"])

if __name__=="__main__":
    raise SystemExit(main())

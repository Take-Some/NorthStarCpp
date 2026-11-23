#!/usr/bin/env python3
"""Validate canonical XML character/prefab bindings across every NorthStar project.

--write regenerates legacy Qt .character.json adapter files from canonical XML.
No YDD/YMT/YTD/YCD binaries are copied or edited. No changes to historical projects.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import re
import shlex
import shutil
from pathlib import Path
from xml.etree import ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
PREFABS=SHARED/"prefabs/characters"
OUT=ROOT/"out/qa/characters"
SAFE=re.compile(r"^[A-Za-z0-9_-]{1,72}$")
PATH=re.compile(r"^(?:characters|animations)/[A-Za-z0-9_./-]+$")
MANIFEST_RE=re.compile(r"prefabs/characters/([A-Za-z0-9_-]+)\.nprefab")
def require(ok:bool,message:str)->None:
    if not ok:raise ValueError(message)
def virtual(path:str)->Path:
    require(bool(PATH.fullmatch(path)) and ".." not in path and
            "//" not in path and "\\" not in path and
            all(piece not in ("",".","..") for piece in path.split("/")),
            "Unsafe VFS path: "+path)
    target=SHARED/path
    require(target.is_file(),"Missing VFS asset: "+path)
    return target
def xml_load(path:str,tag:str)->ET.Element:
    file=virtual(path)
    raw=file.read_bytes()
    require(len(raw)<262144 and b"<!DOCTYPE" not in raw and
            b"<!ENTITY" not in raw and b"<!--" not in raw,
            "Invalid XML declaration in "+path)
    tree=ET.fromstring(raw)
    require(tree.tag==tag and tree.get("version")=="1",
            "Invalid "+tag+" root/version: "+path)
    return tree
def catalog(path:str,stack:tuple[str,...]=())->dict[str,dict]:
    require(path not in stack and len(stack)<12,"Animation include cycle: "+path)
    root=xml_load(path,"AnimationLibrary")
    entries={}
    for node in root:
        if node.tag=="Include":
            other=node.get("src","")
            entries.update(catalog(other,(*stack,path)))
        elif node.tag=="NativeSources":
            index=node.get("index","")
            require(index.startswith("native/") and index.endswith(".xml")
                    and ".." not in index,
                    "Invalid native animation index: "+path)
            virtual(path.rsplit("/",1)[0]+"/"+index)
        elif node.tag=="Animation":
            name=node.get("name","")
            clip=node.get("clip","")
            source=node.get("source","")
            require(bool(re.fullmatch(r"[A-Za-z0-9_-]{1,96}",name)) and
                    bool(re.fullmatch(r"[A-Za-z0-9_^.-]{1,160}",clip)),
                    "Invalid animation name/clip in "+path)
            resolved=source if source.startswith(("characters/","animations/")) else (
                path.rsplit("/",1)[0]+"/"+source)
            require(resolved.endswith(".ycd"),"Animation source is not YCD")
            virtual(resolved)
            entries[name]={"name":name,"source":resolved,"clip":clip}
        else:raise ValueError("Unsupported catalog XML element in "+path)
    require(len(entries)<=512,"Catalog exceeds 512 clips: "+path)
    return entries
def profile(prefab:Path)->dict:
    id=prefab.stem
    require(bool(SAFE.fullmatch(id)),"Invalid prefab ID: "+id)
    relative=f"prefabs/characters/{id}.nprefab"
    manifest=f"characters/{id}/character.xml"
    root=xml_load(manifest,"Character")
    require(root.get("prefab")==relative,"Prefab binding mismatch: "+manifest)
    owner=root.get("resourceOwner",id)
    require(bool(SAFE.fullmatch(owner)),"Invalid resource owner in "+manifest)
    child={x.tag:x for x in root}
    require(len(child)==len(root) and
            set(child)<=set(("Resources","States","Locomotion")) and
            "Resources" in child,"Invalid character XML nodes: "+manifest)
    attrs=child["Resources"].attrib
    for key,ext in {"model":".ydd","skeleton":".ymt",
                     "material":".ymat","textures":".ytd"}.items():
        path=attrs.get(key,"")
        require(path.startswith(f"characters/{owner}/") and
                path.endswith(ext),"Invalid "+key+" for "+id)
        virtual(path)
    lib=attrs.get("animationLibrary","")
    require(lib==f"characters/{owner}/animations/animations.xml",
            "Animation catalog owner mismatch: "+id)
    native=attrs.get("nativeSourceIndex","")
    if native:
        require(native==f"characters/{owner}/animations/native/index.xml",
                "Native animation index belongs to another rig: "+id)
        native_root=xml_load(native,"NativeAnimationLibrary")
        require(native_root.get("character")==owner and
                native_root.get("playable")=="false",
                "Native ICE sources must be explicitly non-playable: "+id)
    clips=catalog(lib)
    states=child.get("States")
    states=dict(states.attrib) if states is not None else {}
    if clips:
        for state,clip in states.items():
            require(clip in clips,"Undefined animation state "+
                    state+" -> "+clip+" in "+manifest)
    for k,v in (child.get("Locomotion").attrib if child.get("Locomotion") is not None else {}).items():
        require(0<=float(v)<=100,"Invalid locomotion "+k+" in "+manifest)
    entity_lines=[x for x in prefab.read_text("utf8").splitlines()
                  if x.startswith("entity ")]
    require(len(entity_lines)>=1,"Prefab missing native entity: "+relative)
    tokens=shlex.split(entity_lines[0])
    require(tokens[7]==attrs["model"],
            "Native prefab YDD differs from character XML: "+relative)
    for line in prefab.read_text("utf8").splitlines():
        if ' "northstar.animation.default" ' in line:
            match=re.search(r'"([0-9a-fA-F]+)"$',line)
            require(match is not None,"Malformed default animation prefab component")
            authored=bytes.fromhex(match.group(1)).decode("utf8")
            idle=clips.get(states.get("idle","idle"))
            require(idle is not None and
                    authored==idle["source"]+"@"+idle["clip"],
                    "Native prefab cache differs from XML default animation: "+relative)
    return {"id":id,"prefab":relative,"manifest":manifest,
            "resourceOwner":owner,"model":attrs["model"],
            "skeleton":attrs["skeleton"],"material":attrs["material"],
            "textures":attrs["textures"],"animationLibrary":lib,
            "animationReady":bool(clips),"clips":list(clips.values()),
            "animationSourceType":(
                "retargeted_fallback" if any(
                    "retargeted_fallback.ycd" in x["source"]
                    for x in clips.values()) else
                ("authored_ycd" if clips else "unavailable")),
            "nativeSourceIndex":native or None,
            "nativeIcePlayable":False,
            "skeletonAnimationCompatibilityVerified":False,
            "states":states}
def derived(info:dict,original:dict)->dict:
    return {"schema":"northstar.character.v1",
      "id":"characters/"+info["id"],
      "display_name":original.get("display_name",info["id"].title()),
      "model":info["model"],"skeleton":info["skeleton"],
      "appearance":{"material":info["material"],"textures":info["textures"]},
      "animations":[{"state":entry["name"],"source":entry["source"],
                     "clip":entry["clip"]} for entry in info["clips"]],
      "animation_library":info["animationLibrary"],
      "generated_from":info["manifest"]}
def main()->int:
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--write",action="store_true",
                    help="regenerate legacy character JSON projections")
    args=ap.parse_args()
    infos=[profile(p) for p in sorted(PREFABS.glob("*.nprefab"))]
    projects={}
    for project in sorted((ROOT.parent/"Projects").iterdir()):
        if not project.is_dir():continue
        active=[]
        for script in project.rglob("playerConfig.js"):
            if "migration" in script.parts or ".bak-" in script.name:continue
            text=script.read_text("utf8")
            refs=MANIFEST_RE.findall(text)
            for id in refs:
                require(any(x["id"]==id for x in infos),
                        "Project selects missing character "+id+": "+str(script))
            if refs:
                require(not re.search(
                    r'animations\s*:\s*\{\s*dictionary\s*:',text),
                    "Duplicated weapon dictionary config: "+str(script))
                require('Assets.weaponAnimations("pistol")' in text,
                    "Project bypasses shared weapon catalog: "+str(script))
            active.extend(refs)
        projects[project.name]=sorted(set(active))
    OUT.mkdir(parents=True,exist_ok=True)
    for info in infos:
        # The preview is its own prefab but shares Ellie's base resource owner.
        if info["resourceOwner"]!=info["id"]:continue
        legacy=SHARED/f"characters/{info['id']}/{info['id']}.character.json"
        if not legacy.exists():continue
        before=legacy.read_bytes()
        expected=derived(info,json.loads(before))
        payload=(json.dumps(expected,indent=2,ensure_ascii=False)+"\n").encode()
        if before!=payload:
            if not args.write:
                raise ValueError("Legacy character adapter stale: "+
                                 legacy.relative_to(ROOT).as_posix()+
                                 " (run --write)")
            backup=OUT/"original_json"/legacy.relative_to(SHARED)
            backup.parent.mkdir(parents=True,exist_ok=True)
            if not backup.exists():backup.write_bytes(before)
            legacy.write_bytes(payload)
    data={"schema":"northstar.character_registry.v1",
          "authority":"character.xml + animations.xml",
          "character_prefabs":infos,"projects":projects,
          "staged_characters":[x["id"] for x in infos if not x["animationReady"]]}
    (OUT/"character_registry.json").write_text(
        json.dumps(data,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    print("PASS:",len(infos),"character prefabs,",
          len(projects),"projects,",
          sum(bool(x["animationReady"]) for x in infos),"animated ready;",
          "staged:",data["staged_characters"])
    for name,refs in projects.items():print("PROJECT",name,refs or "(no character)")
    return 0
if __name__=="__main__":raise SystemExit(main())

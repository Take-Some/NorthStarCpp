#!/usr/bin/env python3
"""Reorganize NorthStarCpp first-party docs into subject directories.

Renames (never deletes) active docs, updates repository links and records
byte-for-byte rollback snapshots under out/qa/docs_organization.
Usage:
  python tools/docs_organize.py --plan
  python tools/docs_organize.py --apply
  python tools/docs_organize.py --verify
"""
from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
from urllib.parse import unquote, urlsplit

ROOT=Path(__file__).resolve().parents[1]
DOCS=ROOT/"docs"
ARCHIVE=ROOT/"out/qa/docs_organization"
KEEP={"INDEX.md","CAPABILITIES.md","CURRENT_STATUS.md","DOC_POLICY.md","START_HERE.md"}
EXACT={
 "ARCHITECTURE.md":"architecture","ENGINE_LAYOUT.md":"architecture",
 "MODULES.md":"architecture","CRASH_REPORTING.md":"architecture",
 "LOGGER.md":"architecture","FLECS_ECS.md":"architecture",
 "AUTHORSHIP.md":"release","BRANDING.md":"release",
 "NORTHSTARCPP_1_0_EXECUTION_PLAN_2026-11-18.md":"release",
 "DISTRIBUTION.md":"release","GCC_DEVELOPMENT_SHELL.md":"release",
 "EDITOR_WORKSPACE.md":"editor","SCRIPTING_API.md":"scripting",
 "UI_API.md":"ui","CAMERA_SYSTEM.md":"camera",
 "VEHICLE_SYSTEM.md":"vehicles","SCENE_V3_STREAMING.md":"world",
 "BINARY_SCENES.md":"world","PREFABS.md":"gameplay",
 "NAC_FORMAT_V1.md":"audio","VFS_SHARED_ASSETS.md":"assets",
 "PERLIN_API.md":"architecture","PERLIN_INTEGRATION.md":"architecture",
 "SAVE_GAME.md":"gameplay","STARTUP_DIAGNOSTICS_AND_BOOT_REPORT_2026-11-15.md":"architecture",
 "STATIC_MESH_OBJ_PIPELINE.md":"assets","TOOLS_UNREAL53_COMPARISON_2026-11-18.md":"editor",
 "VFX_PHASE4_LIGHTS_SURFACES_DECALS_2026-11-18.md":"vfx",
 "VIEWPORT_DRAW_SEPARATE_TU_2026-11-17.md":"rendering",
 "WINDOW_VIEWPORT_DECOMPOSITION_GPU_PROFILE_2026-11-17.md":"rendering",
 "WINDOWS_FILEINFO_ALL_BINARIES_2026-11-15.md":"release",
 "CONTENT_BROWSER_NAVIGATION_PERSISTENCE_2026-11-17.md":"editor",
 "ENGINE_SKY_PROJECT_CONTRACT_VULKAN_EDITOR_2026-11-18.md":"environment",
 "GPU_SKY_ATMOSPHERE_AND_VULKAN_CAPTURE_2026-11-17.md":"environment",
 "WINDOW_SCRIPT_SCENE_ECS_CAMERA_CAPABILITIES_2026-11-17.md":"scripting",
 "CORE_SCRIPT_WEAPON_BALLISTICS_2026-11-17.md":"gameplay",
 "GAMEPLAY_FRAMEWORK_NAVMESH_CAMERA_NPC_QA_2026-11-18.md":"ai",
 "MATERIAL_FUNCTIONS_ASYNC_SHADER_PSO_CACHE_QA_2026-11-15.md":"materials",
 "GPU_PBR_MATERIAL_INTEGRATION_2026-11-14.md":"materials",
}
RULES=(
 ("environment",("TIMECYCLE","CLOUD","ENGINE_SKY","SKY_","ENVIRONMENT","WEATHER")),
 ("materials",("MATERIAL","YMAT")),
 ("physics",("PHYSICS","JOLT","BULLET","COLLISION","VHACD")),
 ("vehicles",("VEHICLE","MT28","BASTION","TRAFFIC","POWERTRAIN")),
 ("animation",("ABBY","ELLIE","ISAAC","ANIMATION","SKELET",
               "ROOT_MOTION","POSE","CLAVICLE","TLOU","GAIT","ANIMMAGIC","IK_")),
 ("audio",("AUDIO","NAC_","FOOTSTEP","SOUND","XVAG")),
 ("vfx",("VFX","PARTICLE","DECAL")),
 ("rendering",("VULKAN","D3D12","D3D11","RENDERER","RENDER_GRAPH",
               "RENDER_PROVIDER","RENDER_","GBUFFER","SHADER","POSTFX",
               "HDR","GPU_","FRAME_PIPELINE")),
 ("ai",("NAVMESH","NPC","CROWD","NAVIGATION","AI_")),
 ("camera",("CAMERA","CINEMATIC","CUTSCENE")),
 ("ui",("NUI","UI_","HUD")),
 ("scripting",("ENGINE_API","SCRIPT","V8","TYPESCRIPT","BINDINGS","SDK")),
 ("editor",("EDITOR","QT_","CONTENT_BROWSER","ASSET_BROWSER",
            "PROJECT_BROWSER","PIE_","GIZMO","OUTLINER","INSPECTOR")),
 ("assets",("ASSET","NEF8","YDD","YTD","NSP_","VFS","MODEL_PIPELINE",
            "TEXTURE","DDC","STREAMING_STABILITY")),
 ("world",("WORLD","SCENE","RUSTSEA","WORLDPARTITION","SECTOR",
           "CITY","PORTAL","HLOD")),
 ("gameplay",("PLAYER","GAMEPLAY","FPS","WEAPON","PISTOL",
              "FIRST_PERSON","PREFAB","BALLISTIC","PICKUP","CHARACTER")),
 ("release",("BUILD","RELEASE","DISTRIBUTION","MIGRATION","FOUNDATION",
             "GCC","ENGINE_CLIENT","PERFORMANCE","QA","PROFILING",
             "NORTHSTAR_","ENGINE_","DOCS_","DOCUMENTATION_"))
)
KEEP_SUBDIRS={"history"}
SCAN=("docs","Projects","tools","tests","engine/northstarcpp",
      "architecture","config",".github")
EXTS={".md",".py",".json",".yml",".yaml",".cmake",".txt",".cpp",
      ".hpp",".h",".cjs",".js",".ts",".ps1",".sh",".xml"}
MDLINK=re.compile(r'(?P<pre>!?\[[^\]\n]*\]\()(?P<url><[^>\n]+>|[^\s)\n]+)(?P<post>[^)\n]*\))')
HTMLLINK=re.compile(r'(?P<pre>(?:href|src)\s*=\s*["\'])(?P<url>[^"\']+)(?P<post>["\'])')
REFLINK=re.compile(r'(?m)^(?P<pre>\s*\[[^\]\n]+\]:\s*)(?P<url><?[^ >\n]+>?)(?P<post>[^\n]*)$')

def category(name):
    if name in EXACT:return EXACT[name]
    u=name.upper()
    for group,words in RULES:
        if any(word in u for word in words):return group
    return "architecture"

def plan():
    candidates=sorted(p for p in DOCS.iterdir()
                      if p.is_file() and p.suffix.lower()==".md"
                      and p.name not in KEEP)
    return {p:p.with_name(p.name).parent/category(p.name)/p.name
            for p in candidates}

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def scan_files():
    collected={ROOT/"README.md",ROOT/"CMakeLists.txt"}
    for folder in SCAN:
        base=ROOT/folder
        if not base.exists():continue
        for p in base.rglob("*"):
            if not p.is_file() or p.suffix.lower() not in EXTS:
                continue
            if (".bak-" in p.name or p.stat().st_size>1500000 or
                any(x in p.parts for x in ("vendor","node_modules","out",".git"))):
                continue
            collected.add(p)
    return sorted(p for p in collected if p.is_file())

def replace_links(content,old,new,redirect):
    def url_change(raw):
        inner=raw[1:-1] if raw.startswith("<") and raw.endswith(">") else raw
        if not inner or inner.startswith(("#","//")):return raw
        try: parts=urlsplit(inner)
        except ValueError:return raw
        if parts.scheme or parts.netloc or not parts.path:return raw
        if "{" in parts.path or "*" in parts.path:return raw
        orig=Path(os.path.normpath(str(old.parent/unquote(parts.path))))
        resolved=redirect.get(orig,orig)
        if resolved==orig and old==new:return raw
        rel=Path(os.path.relpath(resolved,new.parent)).as_posix()
        if unquote(parts.path).endswith("/") and not rel.endswith("/"):rel+="/"
        suffix=("?"+parts.query if parts.query else "")+("#"+parts.fragment if parts.fragment else "")
        out=rel+suffix
        return "<"+out+">" if raw.startswith("<") else out
    for regex in (MDLINK,HTMLLINK,REFLINK):
        content=regex.sub(lambda m:m.group("pre")+url_change(m.group("url"))+
                          m.group("post"),content)
    return content

def compute_updates(redirect):
    # Rewrite actual links for all Markdown, and explicit repository-root
    # docs/FILE.md references in code, JSON, CMake and unfenced snippets.
    updates={}
    files=scan_files()
    for old in files:
        new=redirect.get(old,old)
        raw=old.read_bytes()
        try:before=raw.decode("utf8")
        except UnicodeDecodeError:continue
        text=replace_links(before,old,new,redirect) if old.suffix==".md" else before
        for source,target in redirect.items():
            stem=source.name
            suffix=target.relative_to(ROOT).as_posix()
            # Restrict bare root-doc references. A project-local
            # Projects/Foo/docs/NAME.md must remain untouched.
            pattern=re.compile(r"(?<![A-Za-z0-9_./\\\\])docs[/\\\\]"+
                               re.escape(stem)+r"(?=$|[^A-Za-z0-9_-])")
            text=pattern.sub(
                lambda match: suffix.replace("/",chr(92))
                if chr(92) in match.group(0) else suffix, text)
        if text!=before:updates[old]=text
    return updates

def manifest(redirect,updates):
    return {"schema":1,"migrations":[
        {"from":p.relative_to(ROOT).as_posix(),
         "to":q.relative_to(ROOT).as_posix(),
         "sha256_before":sha(p)} for p,q in sorted(redirect.items())],
        "updated_text_files":[p.relative_to(ROOT).as_posix() for p in sorted(updates)],
        "archive":"out/qa/docs_organization/backup",
        "policy":"Atomic rename without deletion; original bytes backed up before link updates"}

def apply():
    redirect=plan()
    if len(redirect)<100:raise RuntimeError("Refusing partial/repeated migration")
    conflicts=[dst for dst in redirect.values() if dst.exists()]
    if conflicts:raise RuntimeError("Destination collisions: "+repr(conflicts[:10]))
    updates=compute_updates(redirect)
    metadata=manifest(redirect,updates)
    ARCHIVE.mkdir(parents=True,exist_ok=True)
    file=(ARCHIVE/"migration_manifest.json")
    if file.exists():raise RuntimeError("Migration manifest exists; refuse repeated migration")
    # Copy rollback bytes for every moved file and every source needing rewrite.
    for p in sorted(set(redirect)|set(updates)):
        dest=ARCHIVE/"backup"/p.relative_to(ROOT)
        dest.parent.mkdir(parents=True,exist_ok=True)
        shutil.copy2(p,dest)
    file.write_text(json.dumps(metadata,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    for src,dst in redirect.items():
        dst.parent.mkdir(parents=True,exist_ok=True)
        src.rename(dst) # no file deletion, no replacement
    for old,text in updates.items():
        new=redirect.get(old,old)
        new.write_text(text,encoding="utf8",newline="\n")
    print("MOVED",len(redirect),"LINK_UPDATES",len(updates),
          "BY_DIRECTORY",dict(sorted(Counter(q.parent.name for q in redirect.values()).items())))
    print("BACKUPS",str((ARCHIVE/"backup").relative_to(ROOT)))
    print("MANIFEST",str(file.relative_to(ROOT)))

def verify():
    file=ARCHIVE/"migration_manifest.json"
    if not file.exists():raise RuntimeError("Missing migration manifest")
    data=json.loads(file.read_text(encoding="utf8"))
    misses=[entry for entry in data["migrations"]
            if not (ROOT/entry["to"]).is_file() or
            (ROOT/entry["from"]).exists()]
    if misses:raise RuntimeError("Migration incomplete: "+repr(misses[:12]))
    remaining=[p.name for p in DOCS.glob("*.md") if p.name not in KEEP]
    if remaining:raise RuntimeError("Unexpected root docs "+repr(remaining[:10]))
    print("PASS",len(data["migrations"]),"moved;",len(remaining),
          "uncategorized root files; manifest available")

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    actions=parser.add_mutually_exclusive_group(required=True)
    actions.add_argument("--plan",action="store_true")
    actions.add_argument("--apply",action="store_true")
    actions.add_argument("--verify",action="store_true")
    args=parser.parse_args()
    if args.plan:
        m=plan()
        print("TOTAL",len(m))
        print("DIRECTORIES",json.dumps(dict(sorted(Counter(
            p.parent.name for p in m.values()).items())),ensure_ascii=False))
        for k,v in m.items():
            print(k.relative_to(ROOT).as_posix(),"->",v.relative_to(ROOT).as_posix())
    elif args.apply:apply()
    else:verify()

if __name__=="__main__":
    main()

#!/usr/bin/env python3
"""NorthStarCpp workspace wave 2: safe file relocation and read-only CTest guard."""
import argparse
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
CMAKE = ROOT / "engine/northstarcpp/CMakeLists.txt"
TOP = ROOT / "CMakeLists.txt"
EDITOR = ROOT / "engine/northstarcpp/modules/editor"
TESTS = {
    "render_effect_contract_smoke.cpp":"rendering",
    "render_cascaded_shadows_smoke.cpp":"rendering",
    "render_d3d12_texture_pool_smoke.cpp":"rendering",
    "physics_residency_smoke.cpp":"physics",
    "physics_surface_material_smoke.cpp":"physics",
    "skeletal_animation_smoke.cpp":"animation",
    "skeletal_asset_interop_smoke.cpp":"animation",
    "world_foundation_smoke.cpp":"world",
    "scene_hlod_baker_smoke.cpp":"world",
}
QT = {
    "qt_nsp_icons.cpp":"content_browser",
    "qt_nsp_icons.hpp":"content_browser",
    "qt_asset_warnings.cpp":"diagnostics",
    "qt_asset_warnings.hpp":"diagnostics",
}
MOVES = [(f"tests/{n}",f"tests/{domain}/{n}") for n,domain in TESTS.items()]
MOVES += [(f"engine/northstarcpp/modules/editor/{n}",
           f"engine/northstarcpp/modules/editor/{domain}/{n}")
          for n,domain in QT.items()]
INCLUDES = {
    b'#include "qt_nsp_icons.hpp"':b'#include "content_browser/qt_nsp_icons.hpp"',
    b'#include "qt_asset_warnings.hpp"':b'#include "diagnostics/qt_asset_warnings.hpp"',
}
def active_editors():
    return [p for p in EDITOR.rglob("*")
            if p.is_file() and p.suffix in {".cpp",".hpp",".h",".inc"}]

def tracked_clean(name):
    found = subprocess.run(["git","ls-files","--",name],cwd=ROOT,
                           text=True,capture_output=True,check=True).stdout.strip()
    changes = subprocess.run(["git","status","--porcelain","--",name],cwd=ROOT,
                             text=True,capture_output=True,check=True).stdout.strip()
    return bool(found) and not changes

def make_cmake_map():
    mapping = {}
    for old,new in MOVES:
        if old.startswith("engine/"):
            old=old.removeprefix("engine/northstarcpp/")
            new=new.removeprefix("engine/northstarcpp/")
        if old.endswith(".hpp") and "qt_asset_warnings.hpp" not in old:
            continue
        mapping[old.encode()]=new.encode()
    return mapping

def verify():
    issues=[]
    for old,new in MOVES:
        if (ROOT/old).exists(): issues.append("old path exists: "+old)
        if not (ROOT/new).is_file(): issues.append("missing new path: "+new)
    cmake=CMAKE.read_bytes()
    for old,new in make_cmake_map().items():
        if old in cmake: issues.append("stale CMake path: "+old.decode())
        if new not in cmake: issues.append("missing CMake path: "+new.decode())
    if b"northstarcpp_workspace_migration_wave2" not in TOP.read_bytes():
        issues.append("missing CTest gate")
    owner_cpp={ROOT/new for old,new in MOVES if old.startswith("engine/") and new.endswith(".cpp")}
    for p in active_editors()+list((ROOT/"tests").rglob("*.cpp")):
        if p in owner_cpp: continue
        data=p.read_bytes()
        for old in INCLUDES:
            if old in data: issues.append("stale include: "+p.relative_to(ROOT).as_posix())
    for n,domain in TESTS.items():
        p=ROOT/"tests"/domain/n
        if p.is_file() and b'#include "../engine/' in p.read_bytes():
            issues.append("stale relative include: "+n)
    return {"result":"PASS" if not issues else "FAIL",
            "moved":len(MOVES),"tests":len(TESTS),"editor":len(QT),"issues":issues}

def apply():
    for old,new in MOVES:
        if not tracked_clean(old): raise RuntimeError("source not tracked/clean: "+old)
        if not (ROOT/old).is_file() or (ROOT/new).exists():
            raise RuntimeError("source/destination conflict: "+old)
    source=CMAKE.read_bytes()
    for old in make_cmake_map():
        if old not in source: raise RuntimeError("missing CMake source: "+old.decode())
    top=TOP.read_bytes()
    marker=b"        add_test(NAME northstarcpp_documentation_audit"
    if top.count(marker)!=1 or b"northstarcpp_workspace_migration_wave2" in top:
        raise RuntimeError("CTest insertion point missing or already present")
    edited={}
    moved=[]
    new_dirs=set()
    def modify(p,old,new):
        content=p.read_bytes()
        if old not in content: return
        edited.setdefault(p,content)
        p.write_bytes(content.replace(old,new))
    try:
        for old,new in MOVES:
            src,dst=ROOT/old,ROOT/new
            if not dst.parent.is_dir():
                dst.parent.mkdir(parents=True)
                new_dirs.add(dst.parent)
            src.rename(dst)
            moved.append((src,dst))
        for old,new in make_cmake_map().items(): modify(CMAKE,old,new)
        for name,folder in TESTS.items():
            modify(ROOT/"tests"/folder/name,b'#include "../engine/',b'#include "../../engine/')
        owner_cpp={ROOT/new for old,new in MOVES if old.startswith("engine/") and new.endswith(".cpp")}
        for p in active_editors()+list((ROOT/"tests").rglob("*.cpp")):
            if p in owner_cpp: continue
            for old,new in INCLUDES.items(): modify(p,old,new)
        for old,new in MOVES:
            for path in (ROOT/"architecture/capability_registry.json",
                         ROOT/"architecture/gtav_reference_gap_backlog.json"):
                if path.is_file(): modify(path,old.encode(),new.encode())
        dollar=bytes([36])
        addition=(b'        add_test(NAME northstarcpp_workspace_migration_wave2\n'
                  b'            COMMAND "'+dollar+b'{Python3_EXECUTABLE}"\n'
                  b'                "'+dollar+b'{PROJECT_SOURCE_DIR}/tools/dev/migrate_workspace_wave2_20261120.py"\n'
                  b'                --check)\n'
                  b'        set_tests_properties(northstarcpp_workspace_migration_wave2 PROPERTIES\n'
                  b'            WORKING_DIRECTORY "'+dollar+b'{PROJECT_SOURCE_DIR}" TIMEOUT 30)\n')
        if b"\r\n" in top: addition=addition.replace(b"\n",b"\r\n")
        modify(TOP,marker,addition+marker)
        report=verify()
        if report["result"]!="PASS": raise RuntimeError(str(report["issues"]))
        return report
    except Exception:
        for p,data in edited.items(): p.write_bytes(data)
        for src,dst in reversed(moved):
            if dst.exists(): dst.rename(src)
        for p in sorted(new_dirs,key=lambda x:len(x.parts),reverse=True):
            if p.exists() and not any(p.iterdir()): p.rmdir()
        raise

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    opt=parser.add_mutually_exclusive_group(required=True)
    opt.add_argument("--apply",action="store_true")
    opt.add_argument("--check",action="store_true")
    args=parser.parse_args()
    try: report=apply() if args.apply else verify()
    except Exception as error: report={"result":"FAIL","issues":[str(error)]}
    print(json.dumps(report,ensure_ascii=False,indent=2))
    return 0 if report["result"]=="PASS" else 1

if __name__=="__main__":
    raise SystemExit(main())

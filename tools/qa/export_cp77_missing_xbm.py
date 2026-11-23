#!/usr/bin/env python3
"""Export exactly required source RED4 XBM images for original MLTemplates.

The importer can only reference original game texture images whose precise
depot paths were extracted and verified. This tool never invents textures.
"""
from __future__ import annotations
import argparse, json, os, shutil, subprocess, sys, hashlib
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
RAW=PROJECT/"cp77_additional_textures_raw"
TARGET=PROJECT/"cp77_additional_textures_png"
LIST=ROOT/"out/qa/cp77_source_material_rebuild/missing_xbm.json"
STAGE=ROOT/"out/qa/cp77_source_material_rebuild/xbm_staging"
CLI=ROOT/"out/tools/WolvenKit.Console-10.0.0-beta.1/WolvenKit.CLI.exe"
DOTNET=ROOT/"out/tools/dotnet"
GAME=Path(r"C:\Games\Cyberpunk 2077")
PNG_SIGNATURE=bytes((137,80,78,71,13,10,26,10))

def longpath(path):
    path=Path(path).absolute()
    prefix=chr(92)+chr(92)+'?'+chr(92)
    return prefix+str(path) if len(str(path))>=230 and not str(path).startswith(prefix) else str(path)

def run(apply:bool):
    refs=json.loads(LIST.read_text(encoding="utf8"))
    missing=[ref for ref in refs if not (TARGET/Path(ref).with_suffix(".png")).is_file()]
    if not apply:return {"status":"planned","required":len(refs),"missing_png":len(missing)}
    env=os.environ.copy()
    env["DOTNET_ROOT"]=str(DOTNET)
    env["DOTNET_ROOT_X64"]=str(DOTNET)
    STAGE.mkdir(parents=True,exist_ok=True)
    groups=[];batch=[];names=set()
    for ref in missing:
        name=Path(ref).stem.casefold()
        if batch and (len(batch)>=12 or name in names):
            groups.append(batch);batch=[];names=set()
        batch.append(ref);names.add(name)
    if batch:groups.append(batch)
    ready=[];errors={}
    for i,refs in enumerate(groups):
        stage=STAGE/str(i)
        stage.mkdir(parents=True,exist_ok=True)
        inputs=[RAW/Path(ref) for ref in refs]
        for ref,path in zip(refs,inputs):
            if not path.is_file():raise FileNotFoundError(path)
        cp=subprocess.run([str(CLI),"export",*map(str,inputs),
            "-o",str(stage),"-gp",str(GAME),"--uext","png","-v","Quiet"],
            cwd=ROOT,env=env,text=True,encoding="utf8",errors="replace",
            stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=120)
        for ref in refs:
            file=stage/(Path(ref).stem+".png")
            if not file.is_file():
                errors[ref]=f"XBM PNG export missing, WolvenKit code {cp.returncode}"
                continue
            with open(longpath(file),"rb") as source:
                if source.read(8)!=PNG_SIGNATURE:
                    errors[ref]="Invalid original XBM PNG"
                    continue
            dest=TARGET/Path(ref).with_suffix(".png")
            os.makedirs(longpath(dest.parent),exist_ok=True)
            shutil.copyfile(longpath(file),longpath(dest))
            ready.append(ref)
    report={"status":"complete" if not errors else "partial",
            "required":len(json.loads(LIST.read_text(encoding="utf8"))),
            "verified_existing_or_new":sum((TARGET/Path(ref).with_suffix(".png")).exists()
                for ref in json.loads(LIST.read_text(encoding="utf8"))),
            "new_exports":len(ready),"errors":errors}
    report_path=LIST.with_name("new_xbm_report.json")
    report_path.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    return report

if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--apply",action="store_true")
    args=ap.parse_args()
    print(json.dumps(run(args.apply),ensure_ascii=False,indent=2))

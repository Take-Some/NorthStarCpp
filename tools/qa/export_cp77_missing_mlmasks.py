#!/usr/bin/env python3
"""Export precisely identified RED4 MLMask sources with provenance.

Native masklist and all its original PNG slices are preserved at the exact
depot path. A failed group never contaminates other masks.
"""
from __future__ import annotations
import argparse, json, os, shutil, subprocess, sys, time
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
RAW=PROJECT/"cp77_full_masks_raw"
TARGET=PROJECT/"cp77_full_masks_export"
CLI=ROOT/"out/tools/WolvenKit.Console-10.0.0-beta.1/WolvenKit.CLI.exe"
DOTNET=ROOT/"out/tools/dotnet"
GAME=Path(r"C:\Games\Cyberpunk 2077")
LOGS=ROOT/"out/qa/cp77_source_material_rebuild"

def longpath(path):
    path=Path(path).absolute()
    prefix='\\\\?\\'
    return prefix+str(path) if len(str(path))>=230 and not str(path).startswith(prefix) else str(path)

def candidates():
    doc=json.loads((PROJECT/"cp77_full_multilayer_selection.json").read_text(encoding="utf-8"))
    return [ref for ref in doc["selected_masks"]
            if not (TARGET/Path(ref).with_suffix(".masklist")).is_file() and
               (RAW/Path(ref)).is_file()]

def run(apply:bool,batch_size:int):
    missing=candidates()
    if not apply:return {"status":"planned","masks":len(missing)}
    LOGS.mkdir(parents=True,exist_ok=True)
    env=os.environ.copy()
    env["DOTNET_ROOT"]=str(DOTNET)
    env["DOTNET_ROOT_X64"]=str(DOTNET)
    batches=[];group=[];names=set()
    for ref in missing:
        stem=Path(ref).stem.casefold()
        if group and (len(group)>=batch_size or stem in names):
            batches.append(group);group=[];names=set()
        group.append(ref);names.add(stem)
    if group:batches.append(group)
    errors={};success=[];codes=[]
    for index,group in enumerate(batches):
        stage=LOGS/f"mask_stage_{index}"
        stage.mkdir(parents=True,exist_ok=True)
        paths=[RAW/Path(ref) for ref in group]
        z=subprocess.run([str(CLI),"export",*map(str,paths),
                          "-o",str(stage),"-gp",str(GAME),
                          "--uext","png","-v","Quiet"],
                         cwd=ROOT,env=env,text=True,encoding="utf8",
                         errors="replace",stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE,timeout=160)
        codes.append(z.returncode)
        for ref in group:
            stem=Path(ref).stem
            candidate=stage/(stem+".masklist")
            if not candidate.is_file():
                errors[ref]="Original RED4 masklist export missing"
                continue
            srcfolder=stage/(stem+"_layers")
            raw_lines=[line.strip() for line in candidate.read_text(
                encoding="utf-8-sig").splitlines() if line.strip()]
            if not raw_lines:
                errors[ref]="RED4 masklist has no layers"
                continue
            if not all((stage/Path(item)).is_file() for item in raw_lines):
                errors[ref]="Missing exported PNG from masklist"
                continue
            destination=TARGET/Path(ref).with_suffix(".masklist")
            # Long RED4 depot paths exceed the legacy Win32 260-character
            # threshold; use extended-length paths for each copied slice.
            os.makedirs(longpath(destination.parent),exist_ok=True)
            for entry in raw_lines:
                original=stage/Path(entry)
                final=destination.parent/Path(entry)
                os.makedirs(longpath(final.parent),exist_ok=True)
                shutil.copyfile(longpath(original),longpath(final))
            shutil.copyfile(longpath(candidate),longpath(destination))
            success.append(ref)
    result={"status":"complete" if not errors else "partial",
            "requested":len(missing),"verified":len(success),
            "failed":errors,"batches":len(batches),"codes":codes}
    (LOGS/"mask_export_report.json").write_text(
        json.dumps(result,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    return result

if __name__=="__main__":
    ap=argparse.ArgumentParser()
    ap.add_argument("--apply",action="store_true")
    ap.add_argument("--batch-size",type=int,default=12)
    args=ap.parse_args()
    print(json.dumps(run(args.apply,args.batch_size),indent=2,ensure_ascii=False))

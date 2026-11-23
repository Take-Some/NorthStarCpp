#!/usr/bin/env python3
"""Restore exact worldEntityNode .ent -> .app source assets from owned CP77 archives.

No appearance replacement, no synthetic entity assets. Populates only missing
original, path-hash-addressed sources; rendering integration is a separate step.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.dev.cp77_entity_visual_actors import ENTS,APPS,SECTORS,ref_path
from tools.qa.extract_cp77_by_hash import fnv1a64
from tools.qa.recover_cp77_benchmark_variant_sectors import GAME,CLI,DOTNET

QA=ROOT/"out/qa/cp77_opt_round7/entity_source_recovery"
ARCHIVES=("basegame_3_nightcity.archive","basegame_4_gamedata.archive",
          "basegame_4_appearance.archive","basegame_1_engine.archive")
CONTENT=GAME/"archive/pc/content"

def all_template_refs():
    rows=set()
    for f in sorted(SECTORS.rglob("*.streamingsector.json")):
        root=json.loads(f.read_text(encoding="utf8"))["Data"]["RootChunk"]
        for raw in (n.get("Data",{}) for n in root.get("nodes",[])):
            if raw.get("$type")!="worldEntityNode":continue
            value=ref_path(raw.get("entityTemplate"),".ent")
            if value:rows.add(value)
    return sorted(rows)

def all_appearance_refs(templates):
    refs=set()
    for ref in templates:
        p=ENTS/Path(ref).with_suffix(".ent.json")
        if not p.is_file():continue
        doc=json.loads(p.read_text(encoding="utf8"))["Data"]["RootChunk"]
        for row in doc.get("appearances",[]):
            ref=ref_path(row.get("appearanceResource"),".app")
            if ref:refs.add(ref)
    return sorted(refs)

def existing(ref,root,ext):
    return (root/Path(ref).with_suffix(ext+".json")).is_file()

def invoke(args,timeout=180):
    env=os.environ.copy()
    env["DOTNET_ROOT"]=env["DOTNET_ROOT_X64"]=str(DOTNET)
    result=subprocess.run([str(CLI),*args],cwd=ROOT,env=env,
                          capture_output=True,text=True,encoding="utf8",
                          errors="replace",timeout=timeout)
    return {"command":args[0],"returncode":result.returncode,
            "stderr":result.stderr[-550:],"stdout":result.stdout[-250:]}

def extract_missing(missing,root,ext):
    if not missing:return []
    QA.mkdir(parents=True,exist_ok=True)
    root.mkdir(parents=True,exist_ok=True)
    hashlist=QA/("missing_"+ext.lstrip(".")+"_sha64.txt")
    hashlist.write_text("\n".join(str(fnv1a64(ref)) for ref in missing)+"\n",
                        encoding="ascii")
    commands=[]
    for name in ARCHIVES:
        archive=CONTENT/name
        if archive.is_file():
            commands.append(invoke(["unbundle","-p",str(archive),
                                    "-o",str(root),"--hash",str(hashlist),
                                    "-v","Quiet"],timeout=160))
    commands.append(invoke(["convert","s",str(root),"-r",
                            r"\." + ext.lstrip(".") + "$","-v","Quiet"],timeout=160))
    return commands

def inventory():
    templates=all_template_refs()
    appearances=all_appearance_refs(templates)
    missing_ent=[ref for ref in templates if not existing(ref,ENTS,".ent")]
    missing_app=[ref for ref in appearances if not existing(ref,APPS,".app")]
    return templates,appearances,missing_ent,missing_app

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    templates,appearances,missing_ent,missing_app=inventory()
    before={"templates":len(templates),"appearance_references":len(appearances),
            "missing_entity_templates":len(missing_ent),
            "missing_appearance_resources":len(missing_app)}
    commands=[]
    if args.apply:
        commands+=extract_missing(missing_ent,ENTS,".ent")
        templates,appearances,remaining_ent,missing_app=inventory()
        commands+=extract_missing(missing_app,APPS,".app")
    _,appearances,remaining_ent,remaining_app=inventory()
    report={"schema":"northstar.cp77.source-entity-appearance-recovery.v1",
            "status":"INCOMPLETE" if remaining_ent or remaining_app
                     else "SOURCE_RESOURCES_PRESENT",
            "apply":bool(args.apply),
            "before":before,
            "after":{"entity_templates":len(templates),
                     "appearance_references":len(appearances),
                     "unresolved_entity_template_files":len(remaining_ent),
                     "unresolved_appearance_resource_files":len(remaining_app)},
            "source_provenance":[],
            "commands":commands,
            "note":"Source files on disk are not proof of resolved actor visual components; rebuild/re-audit is required"}
    for ref,root,ext in ([(r,ENTS,".ent") for r in templates]
                         +[(r,APPS,".app") for r in appearances]):
        path=root/Path(ref).with_suffix(ext+".json")
        if not path.is_file():continue
        report["source_provenance"].append({
            "depot_path":ref,
            "decoded_source_path":str(path),
            "sha256":hashlib.sha256(path.read_bytes()).hexdigest()})
    QA.mkdir(parents=True,exist_ok=True)
    (QA/"entity_appearance_recovery.json").write_text(
        json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print(json.dumps({k:v for k,v in report.items() if k!="source_provenance"},
                     ensure_ascii=False,indent=2))
    return 0 if report["status"]=="SOURCE_RESOURCES_PRESENT" else 2

if __name__=="__main__":
    raise SystemExit(main())

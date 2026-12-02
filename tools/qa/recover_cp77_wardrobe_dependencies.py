#!/usr/bin/env python3
"""Recover transitive RED4 material dependencies from source mesh metadata.
Never modifies the installed game or marks unresolved materials as runtime-ready.
"""
from __future__ import annotations
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path, PureWindowsPath
import re
import subprocess

ROOT=Path(__file__).resolve().parents[2]
STAGE=ROOT.parent/"TMP/CP77WardrobeRegistry"
GAME=Path(r"C:\Games\Cyberpunk 2077")
TOOL=ROOT.parent/"Tools/third_party/WolvenKitCLI"
ARCHIVES=("content/basegame_4_appearance.archive","content/basegame_4_gamedata.archive",
          "content/basegame_1_engine.archive","content/basegame_3_nightcity.archive",
          "content/basegame_2_mainmenu.archive","ep1/ep1_1_nightcity.archive",
          "ep1/ep1_2_gamedata.archive")
ALLOWED={".mi",".mt",".mlsetup",".mlmask",".mltemplate",".xbm",".hp",".gradient"}
def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def fnv(ref):
    value=14695981039346656037
    for b in ref.lower().replace("/","\\").encode("utf8"):
        value=((value^b)*1099511628211)&0xffffffffffffffff
    return str(value)
def refs(obj, found):
    if isinstance(obj,dict):
        path=obj.get("DepotPath")
        if isinstance(path,dict):
            v=path.get("$value")
            if isinstance(v,str) and v and Path(v).suffix.lower() in ALLOWED and ("\\" in v or "/" in v):
                found.add(v.replace("/","\\").lower())
        for v in obj.values():refs(v,found)
    elif isinstance(obj,list):
        for v in obj:refs(v,found)
def metadata(raw):
    docs=[]
    for f in sorted(raw.rglob("*.json")):
        if not f.name.endswith(tuple(x+".json" for x in ("mesh","mi","mt","mlsetup","mlmask","mltemplate","hp","gradient"))):
            continue
        try:
            doc=json.loads(f.read_text("utf-8-sig"))
        except (ValueError,UnicodeError):continue
        if isinstance(doc,dict) and "Data" in doc:
            docs.append((f,doc))
    return docs
def build(root):
    raw=root/"raw"
    records={}
    files=metadata(raw)
    for source,doc in files:
        found=set()
        refs(doc.get("Data",doc),found)
        for ref in sorted(found):
            obj=records.setdefault(ref,dict(depotPath=ref,depotHash=fnv(ref),referencedBy=[]))
            obj["referencedBy"].append(str(source.relative_to(raw)).replace("\\","/"))
    deps=[]
    for ref in sorted(records):
        row=records[ref]
        f=raw/Path(PureWindowsPath(ref))
        row["extracted"]=f.is_file()
        row["converted"]=(raw/Path(PureWindowsPath(ref+".json"))).is_file()
        if f.is_file():row["sourceSha256"]=sha(f)
        deps.append(row)
    models=[]
    for batch in (root/"first_batch.json",root/"second_batch.json"):
        if not batch.is_file():continue
        for entry in json.loads(batch.read_text("utf8"))["extracted"]:
            original=raw/Path(PureWindowsPath(entry["depotPath"]))
            if not original.is_file() or sha(original)!=entry["sourceSha256"]:
                raise ValueError("Source hash mismatch: "+str(original))
            name=PureWindowsPath(entry["depotPath"]).stem
            glbs=list((root/"export").rglob(name+".glb"))
            if not glbs or len({sha(x) for x in glbs})!=1:raise ValueError("Missing or ambiguous GLB: "+name+" "+str(len(glbs)))
            glbs.sort(key=lambda x:(x.parent==root/"export",str(x)))
            meta=raw/Path(PureWindowsPath(entry["depotPath"]+".json"))
            data=json.loads(meta.read_text("utf-8-sig"))["Data"]["RootChunk"]
            appearances=[]
            for a in data.get("appearances",[]):
                ad=a.get("Data") or {}
                appearances.append(dict(name=ad.get("name",{}).get("$value"),materials=[x.get("$value") for x in ad.get("chunkMaterials",[])]))
            models.append(dict(id=name,source=entry["depotPath"],sourceSha256=sha(original),glb=str(glbs[0].relative_to(root)).replace("\\","/"),glbSha256=sha(glbs[0]),appearances=appearances,materialCount=len(data.get("materialEntries",[])),materialDependencies=sorted(set(row["depotPath"] for row in deps if str(meta.relative_to(raw)).replace("\\","/") in row["referencedBy"])),runtimeSelectable=False))
    report=dict(schema="northstar.cp77.wardrobe.dependencies.v1",source="original RED4 archive metadata",materialPolicy="referenced files only; no implicit fallback",models=models,dependencies=deps,statistics=dict(convertedDocs=len(files),sourceModels=len(models),dependencyCount=len(deps),extractedCount=sum(x["extracted"] for x in deps),missingCount=sum(not x["extracted"] for x in deps),byExtension=dict(Counter(PureWindowsPath(x["depotPath"]).suffix.lower() for x in deps))))
    temp=root/"material_dependencies.pending"
    temp.write_text(json.dumps(report,indent=2)+"\n","utf8")
    os.replace(temp,root/"material_dependencies.json")
    return report
def execute(args):
    root=args.output
    report=build(root)
    print("DEPENDENCIES",report["statistics"],flush=True)
    if not args.extract:return
    missing=[x for x in report["dependencies"] if not x["extracted"]]
    if not missing:
        print("DEPENDENCY_CLOSURE_PASS: nothing to extract")
        return
    if len(missing)>args.max_files:
        raise ValueError(f"Requested {len(missing)} dependencies exceeds explicit --max-files={args.max_files}")
    hashes=root/"material_depot_hashes.txt"
    hashes.write_text("\n".join(x["depotHash"] for x in missing)+"\n","ascii")
    env=dict(os.environ,DOTNET_ROOT=str(TOOL/"dotnet10"),DOTNET_ROOT_X64=str(TOOL/"dotnet10"))
    cli=TOOL/"10.0.0-beta.1/WolvenKit.CLI.exe"
    for name in ARCHIVES:
        archive=args.game/"archive/pc"/name
        if not archive.is_file():continue
        cmd=[str(cli),"unbundle",str(archive),"-o",str(root/"raw"),"--hash",str(hashes),"-v","Quiet"]
        p=subprocess.run(cmd,env=env,capture_output=True,text=True,errors="replace",timeout=args.timeout)
        if p.returncode not in (0,3):raise RuntimeError(f"unbundle failed {name}: {p.returncode}: {p.stderr[-500:]}")
        print("UNBUNDLE",name,"ok",flush=True)
    if args.convert:
        p=subprocess.run([str(cli),"convert","s",str(root/"raw"),"-r",r"\.(?:mi|mt|mlsetup|mlmask|mltemplate|hp|gradient)$","-v","Quiet"],env=env,capture_output=True,text=True,errors="replace",timeout=args.timeout)
        if p.returncode!=0:raise RuntimeError("convert failure: "+p.stdout[-1000:]+p.stderr[-500:])
        print("CONVERT material deps ok",flush=True)
    print("AFTER",build(root)["statistics"])
if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output",type=Path,default=STAGE)
    p.add_argument("--game",type=Path,default=GAME)
    p.add_argument("--extract",action="store_true")
    p.add_argument("--convert",action="store_true")
    p.add_argument("--max-files",type=int,default=500)
    p.add_argument("--timeout",type=int,default=120)
    p.add_argument("--until-closed",action="store_true",help="repeat dependency closure until no unresolved refs remain")
    args=p.parse_args()
    if args.until_closed:
        if not args.extract or not args.convert:raise ValueError("--until-closed requires --extract --convert")
        for iteration in range(12):
            before=build(args.output)["statistics"]
            if before["missingCount"]==0:
                print("COMPLETE",before);break
            execute(args)
            after=build(args.output)["statistics"]
            print("CLOSURE_ROUND",iteration+1,after,flush=True)
            if after["extractedCount"]<=before["extractedCount"] and after["convertedDocs"]<=before["convertedDocs"]:
                raise RuntimeError("No progress resolving RED4 material dependencies")
        else:raise RuntimeError("Maximum dependency closure passes exceeded")
    else:execute(args)

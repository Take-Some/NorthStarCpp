#!/usr/bin/env python3
"""Recover exact, verified RED4 XBM sources from the user's local game.
No guessed path or substitute texture. All archive reads are read-only.
"""
from __future__ import annotations
import argparse,hashlib,json,os,shutil,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
GAME=Path(r"C:\Games\Cyberpunk 2077")
CLI=ROOT/"out/tools/WolvenKit.Console-10.0.0-beta.1/WolvenKit.CLI.exe"
DOTNET=ROOT/"out/tools/dotnet"
OUT=ROOT/"out/qa/cp77_opt_round6/xbm_recovery"
RAW=OUT/"raw"
PNG=OUT/"png"
TARGET=PROJECT/"cp77_additional_textures_png"
def hash64(path):
    h=14695981039346656037
    for c in path.lower().encode("utf8"):
        h=((h^c)*1099511628211)&0xffffffffffffffff
    return h

def run(apply:bool):
    selection=json.loads((PROJECT/"cp77_additional_material_manifest.json").read_text(encoding="utf8"))
    refs=selection["unresolved_source_textures"]
    if not apply:return {"status":"planned","exact_source_paths":refs}
    if not CLI.exists() or not DOTNET.exists():
        raise RuntimeError("Original WolvenKit or dotnet runtime unavailable")
    OUT.mkdir(parents=True,exist_ok=True)
    RAW.mkdir(parents=True,exist_ok=True)
    PNG.mkdir(parents=True,exist_ok=True)
    hashfile=OUT/"required_hashes.txt"
    hashfile.write_text("\n".join(str(hash64(x)) for x in refs)+"\n",encoding="ascii")
    env=os.environ.copy()
    env["DOTNET_ROOT"]=env["DOTNET_ROOT_X64"]=str(DOTNET)
    archives=[
        "basegame_3_nightcity.archive",
        "basegame_3_nightcity_terrain.archive",
        "basegame_4_gamedata.archive",
        "basegame_4_appearance.archive",
        "basegame_1_engine.archive",
    ]
    results=[]
    for name in archives:
        missing=[x for x in refs if not (RAW/Path(x)).is_file()]
        if not missing:break
        archive=GAME/"archive/pc/content"/name
        if not archive.exists():continue
        hashes=OUT/"pending_hashes.txt"
        hashes.write_text("\n".join(str(hash64(x)) for x in missing)+"\n",encoding="ascii")
        try:
            cp=subprocess.run([str(CLI),"unbundle","-p",str(archive),
                "-o",str(RAW),"--hash",str(hashes),"-v","Quiet"],
                cwd=ROOT,env=env,capture_output=True,text=True,
                encoding="utf8",errors="replace",timeout=100)
            results.append({"archive":name,"exit":cp.returncode,
                "found":sum((RAW/Path(x)).is_file() for x in refs),
                "stderr":cp.stderr[-700:]})
        except subprocess.TimeoutExpired:
            results.append({"archive":name,"exit":"timeout"})
    recovered=[]
    failed={}
    for ref in refs:
        source=RAW/Path(ref)
        if not source.is_file():
            failed[ref]="Original game archive does not contain the requested XBM hash"
            continue
        stage=PNG/hashlib.sha1(ref.encode()).hexdigest()[:12]
        stage.mkdir(parents=True,exist_ok=True)
        try:
            cp=subprocess.run([str(CLI),"export",str(source),
                "-o",str(stage),"-gp",str(GAME),"--uext","png","-v","Quiet"],
                cwd=ROOT,env=env,capture_output=True,text=True,
                encoding="utf8",errors="replace",timeout=90)
            candidates=list(stage.rglob(Path(ref).stem+".png"))
            if not candidates:
                failed[ref]="WolvenKit PNG export unavailable (exit %s)"%cp.returncode
                continue
            data=candidates[0].read_bytes()
            if data[:8]!=bytes((137,80,78,71,13,10,26,10)):
                failed[ref]="Invalid PNG signature"
                continue
            target=TARGET/Path(ref).with_suffix(".png")
            target.parent.mkdir(parents=True,exist_ok=True)
            if target.exists():
                if target.read_bytes()!=data:
                    failed[ref]="Existing original PNG differs; refusing overwrite"
                    continue
            else:
                shutil.copyfile(candidates[0],target)
            recovered.append({"source":ref,"bytes":len(data)})
        except (OSError,subprocess.TimeoutExpired) as ex:
            failed[ref]=str(ex)[:200]
    report={"status":"complete" if not failed else "partial",
        "required":len(refs),"recovered":recovered,"failed":failed,
        "archive_steps":results}
    (OUT/"report.json").write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    return report

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    print(json.dumps(run(args.apply),ensure_ascii=False,indent=2))

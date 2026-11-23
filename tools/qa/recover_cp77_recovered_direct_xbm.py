#!/usr/bin/env python3
"""Recover only source-verifiable direct colour/normal/roughness XBM maps.

FX noise, mask resources and unknown shader parameters are deliberately NOT
mapped to PBR base colour. Existing texture dictionary entries remain stable.
"""
from __future__ import annotations
import argparse,hashlib,json,os,shutil,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.extract_cp77_by_hash import fnv1a64
from tools.expand_cp77_material_textures import SKIP,role,alias
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
OUT=ROOT/"out/qa/cp77_opt_round7"
STAGE=OUT/"direct_xbm_stage"
TARGET=PROJECT/"cp77_additional_textures_png"
SELECT=PROJECT/"cp77_additional_texture_selection.json"
CLI=ROOT/"out/tools/WolvenKit.Console-10.0.0-beta.1/WolvenKit.CLI.exe"
DOTNET=ROOT/"out/tools/dotnet"
GAME=Path(r"C:\Games\Cyberpunk 2077")
ARCHIVES=("basegame_3_nightcity.archive","basegame_4_gamedata.archive",
          "basegame_4_appearance.archive","basegame_1_engine.archive")

def sources():
    audit=json.loads((OUT/"recovered_direct_xbm_audit.json").read_text(encoding="utf8"))
    selected=json.loads(SELECT.read_text(encoding="utf8"))["selected"]
    return [(path,weight) for path,weight in audit["top_original_xbm"]
            if path not in selected and role(path)
            and not any(skip in path.lower() for skip in SKIP)
            and r"\surfaces\masks" not in path.lower()
            and "\\fx\\" not in path.lower()]

def run(apply:bool,timeout:int):
    required=sources()
    result={"schema":"northstar.cp77.recovered-direct-xbm.v1",
            "source_refs":len(required),
            "selected_original_paths":[x for x,_ in required],
            "status":"planned"}
    if not apply:return result
    STAGE.mkdir(parents=True,exist_ok=True)
    raw=STAGE/"raw";raw.mkdir(parents=True,exist_ok=True)
    env=os.environ.copy();env["DOTNET_ROOT"]=env["DOTNET_ROOT_X64"]=str(DOTNET)
    for archive in ARCHIVES:
        missing=[p for p,_ in required if not (raw/Path(p)).is_file()]
        if not missing:break
        hashes=STAGE/"missing_hashes.txt"
        hashes.write_text("\n".join(str(fnv1a64(p)) for p in missing)+"\n",encoding="ascii")
        file=GAME/"archive/pc/content"/archive
        if not file.is_file():continue
        subprocess.run([str(CLI),"unbundle","-p",str(file),"-o",str(raw),
                        "--hash",str(hashes),"-v","Quiet"],cwd=ROOT,env=env,
                       capture_output=True,text=True,encoding="utf8",
                       errors="replace",timeout=timeout)
    recovered=[];failed={}
    for path,_ in required:
        original=raw/Path(path)
        if not original.is_file():
            failed[path]="Original XBM not found in archives"
            continue
        stage=STAGE/"png"/hashlib.sha1(path.encode()).hexdigest()[:12]
        stage.mkdir(parents=True,exist_ok=True)
        cp=subprocess.run([str(CLI),"export",str(original),"-o",str(stage),
                           "-gp",str(GAME),"--uext","png","-v","Quiet"],
                          cwd=ROOT,env=env,capture_output=True,text=True,
                          encoding="utf8",errors="replace",timeout=timeout)
        png=list(stage.rglob(Path(path).stem+".png"))
        if not png:
            failed[path]="WolvenKit XBM export failed: "+str(cp.returncode)
            continue
        data=png[0].read_bytes()
        if not data.startswith(bytes((137,80,78,71,13,10,26,10))):
            failed[path]="Invalid original PNG signature"
            continue
        target=TARGET/Path(path).with_suffix(".png")
        target.parent.mkdir(parents=True,exist_ok=True)
        if target.exists() and target.read_bytes()!=data:
            failed[path]="Existing PNG differs; refusing overwrite"
            continue
        if not target.exists():shutil.copy2(png[0],target)
        recovered.append({"source":path,"sha256":hashlib.sha256(data).hexdigest(),
                          "bytes":len(data)})
    result.update({"status":"complete" if not failed else "partial",
                   "recovered":recovered,"failed":failed})
    (OUT/"recovered_direct_xbm.json").write_text(
        json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    return result

if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--apply",action="store_true")
    ap.add_argument("--timeout",type=int,default=100)
    args=ap.parse_args()
    result=run(args.apply,args.timeout)
    print(json.dumps(result,ensure_ascii=False,indent=2))
    raise SystemExit(2 if result["status"]=="partial" else 0)

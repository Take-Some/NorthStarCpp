#!/usr/bin/env python3
"""Export exact original RED4 character MLMask RGBA slices, no guessed masks."""
from __future__ import annotations
from pathlib import Path
import hashlib,json,os,subprocess
ROOT=Path(__file__).resolve().parents[2]
WORK=ROOT/"out/qa/cp77_real_variants"
CLI=ROOT.parent/"Tools/third_party/WolvenKitCLI/10.0.0-beta.1/WolvenKit.CLI.exe"
GAME=r"C:\Games\Cyberpunk 2077"
DOT=r"C:\Games\UE_5.8\Engine\Binaries\ThirdParty\DotNet\10.0\win-x64"
NAMED={
"female_corporate_01":["t1_035_wa_shirt__suit","t2_120_wa_jacket__suit_01","s1_027_wa_shoe__heel_pointy"],
"female_casual_02":["t1_019_wa_tshirt__short"],
"female_streetworn_01":["t1_007_wa_shirt__lumberjack","t2_088_wa_jacket__rogue","l1_004_wa_pants__sweatpants","s1_066_wa_boot__bovver"],
"female_punk_01":["t1_074_waf_tank__torn_shirt","t2_098_wa_jacket__bomber_jacket","l1_063_pwa_pants__leather","s1_066_wa_boot__bovver"]}
def main():
    originals=json.loads((WORK/"source_material_dependencies.json").read_text("utf8"))["items"]
    env=os.environ.copy();env["DOTNET_ROOT"]=DOT;env["DOTNET_ROOT_X64"]=DOT
    report={}
    for variant,names in NAMED.items():
        report[variant]={}
        for key in names:
            match=next((v["mlmask"] for v in originals[key]["sections"]
                        if v.get("mlmask")),None)
            if not match:raise ValueError("No original MLMask "+key)
            src=WORK/"dependencies_masks"/Path(match.replace("\\","/"))
            if not src.is_file():raise FileNotFoundError(src)
            name=src.stem
            stage=WORK/"mask_exports"/name
            stage.mkdir(parents=True,exist_ok=True)
            marker=stage/(name+".masklist")
            if not marker.is_file():
                cmd=[str(CLI),"export",str(src),"-o",str(stage),
                     "-gp",GAME,"--uext","png","-v","Quiet"]
                with (stage/"export.log").open("wb") as f:
                    result=subprocess.run(cmd,cwd=CLI.parent,env=env,
                                          stdout=f,stderr=subprocess.STDOUT,timeout=80)
                if result.returncode or not marker.is_file():
                    print('FAILED',key,'EXIT',result.returncode,
                          (stage/"export.log").read_text("utf8",errors="replace")[-440:],
                          flush=True)
                    continue
            refs=[x.strip() for x in marker.read_text("utf-8-sig").splitlines() if x.strip()]
            imgs=[stage/Path(x.replace("\\","/")) for x in refs]
            if not imgs or any(not f.is_file() or f.read_bytes()[:8]!=b"\x89PNG\r\n\x1a\n" for f in imgs):
                raise ValueError("RED4 MLMask export lacks verified source PNG: "+key)
            report[variant][key]={
              "red4_mask":match,
              "original_sha256":hashlib.sha256(src.read_bytes()).hexdigest(),
              "manifest":str(marker),
              "slices":[{"file":str(f),"bytes":f.stat().st_size,
                         "sha256":hashlib.sha256(f.read_bytes()).hexdigest()}
                        for f in imgs],
            }
            print("MASK",variant,key,"SLICES",len(imgs),flush=True)
    (WORK/"npc_source_masks.json").write_text(
        json.dumps(report,ensure_ascii=False,indent=2)+"\n","utf8")
    print('MASK_EXPORT_TOTAL',sum(len(y) for y in report.values()),flush=True)
if __name__=="__main__":main()

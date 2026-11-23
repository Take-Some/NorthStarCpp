#!/usr/bin/env python3
"""Uncook exact original RED4 normal/albedo/roughness dependencies to QA stage."""
from pathlib import Path
import json,re,subprocess,os,collections
ROOT=Path(__file__).resolve().parents[2]
STAGE=ROOT/"out/qa/cp77_real_variants"
GAME=Path(r"C:\Games\Cyberpunk 2077")
CLI=ROOT.parent/"Tools/third_party/WolvenKitCLI/10.0.0-beta.1/WolvenKit.CLI.exe"
DOTNET=r"C:\Games\UE_5.8\Engine\Binaries\ThirdParty\DotNet\10.0\win-x64"
def main():
    audit=json.loads((STAGE/"source_material_dependencies.json").read_text("utf8"))
    refs=audit["dependencies"]
    env=os.environ.copy();env["DOTNET_ROOT"]=DOTNET;env["DOTNET_ROOT_X64"]=DOTNET
    cases=[("textures",".xbm",["--uext","png"]),
           ("setups",".mlsetup",["--serialize"]),
           ("masks",".mlmask",["--serialize"])]
    for tag,ext,flags in cases:
        names=sorted({Path(v.replace("\\","/")).name for v in refs
                      if v.lower().endswith(ext) and
                      not v.startswith("engine\\")})
        if not names:continue
        regex="(?:"+"|".join(re.escape(v) for v in names)+")$"
        output=STAGE/("dependencies_"+tag)
        raw=STAGE/("dependencies_"+tag+"_raw")
        output.mkdir(parents=True,exist_ok=True)
        raw.mkdir(parents=True,exist_ok=True)
        cmd=[str(CLI),"uncook",str(GAME/"archive/pc/content/basegame_4_appearance.archive"),
             "--outpath",str(output),"--raw",str(raw),
             "--gamepath",str(GAME),"--regex",regex,*flags]
        log=STAGE/("dependencies_"+tag+".log")
        with log.open("wb") as f:
            call=subprocess.run(cmd,env=env,cwd=CLI.parent,
                                stdout=f,stderr=subprocess.STDOUT,timeout=90)
        extracted=[p for p in output.rglob("*") if p.is_file()]
        exported=[p for p in raw.rglob("*") if p.is_file()]
        print("CATEGORY",tag,"REQUESTED",len(names),
              "RESOURCE_FILES",len(extracted),"EXPORT_FILES",len(exported),
              "RESULT",call.returncode,flush=True)
        lines=log.read_text("utf8",errors="replace").splitlines()
        for line in lines:
            if "Error" in line or "Warning" in line:print("WARN",line[-270:])
    print('DONE original dependency import',flush=True)
if __name__=="__main__":
    main()

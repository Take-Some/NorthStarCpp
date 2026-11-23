#!/usr/bin/env python3
from pathlib import Path
import os,re,subprocess,json
ROOT=Path(__file__).resolve().parents[2]
WORK=ROOT/"out/qa/cp77_real_variants"
CLI=ROOT.parent/"Tools/third_party/WolvenKitCLI/10.0.0-beta.1/WolvenKit.CLI.exe"
GAME=Path(r"C:\Games\Cyberpunk 2077")
DOT=r"C:\Games\UE_5.8\Engine\Binaries\ThirdParty\DotNet\10.0\win-x64"
def main():
    names=set()
    jsons=list((WORK/"templates_json").rglob("*.mltemplate.json"))
    for f in jsons:
        x=json.loads(f.read_text("utf8"))["Data"]["RootChunk"]
        for k in ("colorTexture","normalTexture","roughnessTexture","metalnessTexture"):
            ref=x.get(k,{}).get("DepotPath",{}).get("$value")
            if (not ref or not ref.lower().endswith(".xbm") or
                ref.lower().endswith(("\\default\\black.xbm","\\default\\white.xbm"))):
                continue
            names.add(Path(ref.replace("\\","/")).name)
    print('TEXTURES',len(names),sorted(names),flush=True)
    if not names:raise ValueError("No original template textures")
    rx="(?:"+"|".join(re.escape(x) for x in sorted(names))+")$"
    dst=WORK/"template_texture_depot"
    raw=WORK/"template_texture_png"
    dst.mkdir(exist_ok=True);raw.mkdir(exist_ok=True)
    env=os.environ.copy();env["DOTNET_ROOT"]=DOT;env["DOTNET_ROOT_X64"]=DOT
    cmd=[str(CLI),"uncook",str(GAME/"archive/pc/content"),
         "-o",str(dst),"-or",str(raw),"-gp",str(GAME),
         "-r",rx,"--uext","png"]
    log=WORK/"template_texture_uncook.log"
    with log.open("wb") as f:
        r=subprocess.run(cmd,stdout=f,stderr=subprocess.STDOUT,
                         env=env,cwd=CLI.parent,timeout=90)
    found=[f for f in raw.rglob("*.png")]
    print('RETURN',r.returncode,'PNG',len(found),'SOURCE_XBM',len(list(dst.rglob("*.xbm"))),flush=True)
    missing=[n for n in names if not any(f.name==n.replace(".xbm",".png") for f in found)]
    print('MISSING',missing,flush=True)
    if missing:raise FileNotFoundError("Missing original template textures")
if __name__=="__main__":main()

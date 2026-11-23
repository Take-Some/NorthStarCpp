#!/usr/bin/env python3
"""Extract exact selected MLSetup dependencies and material template metadata."""
from __future__ import annotations
import subprocess,os,re,json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
WORK=ROOT/"out/qa/cp77_real_variants"
GAME=Path(r"C:\Games\Cyberpunk 2077")
CLI=ROOT.parent/"Tools/third_party/WolvenKitCLI/10.0.0-beta.1/WolvenKit.CLI.exe"
DOT=r"C:\Games\UE_5.8\Engine\Binaries\ThirdParty\DotNet\10.0\win-x64"
def run(cmd,log,env):
    with log.open("wb") as o:
        result=subprocess.run([str(CLI),*cmd],cwd=CLI.parent,env=env,
                              stdout=o,stderr=subprocess.STDOUT,timeout=80)
    print('RESULT',result.returncode,log.name,flush=True)
    txt=log.read_text('utf8',errors='replace')
    for line in txt.splitlines():
        if 'Error' in line or 'Warning' in line:
            print('WARN',line[:250],flush=True)
    return result.returncode
def main():
    dep=json.loads((WORK/"source_material_dependencies.json").read_text("utf8"))
    names={Path(x.replace("\\","/")).name for x in dep["dependencies"]
           if x.endswith(".mlsetup")}
    regex="(?:"+"|".join(re.escape(x) for x in sorted(names))+")$"
    env=os.environ.copy()
    env["DOTNET_ROOT"]=DOT
    env["DOTNET_ROOT_X64"]=DOT
    a=str(GAME/"archive/pc/content/basegame_4_appearance.archive")
    depot=WORK/"setup_depot";depot.mkdir(exist_ok=True)
    jsons=WORK/"setup_json";jsons.mkdir(exist_ok=True)
    run(['extract',a,'-o',str(depot),'-r',regex],
        WORK/"setup_extract.log",env)
    allfiles=list(depot.rglob("*.mlsetup"))
    print('EXTRACTED_SETUPS',len(allfiles),flush=True)
    run(['convert','serialize',str(depot),'-o',str(jsons),
         '-w','*.mlsetup'],WORK/"setup_serialize.log",env)
    found=list(jsons.rglob("*.mlsetup.json"))
    print('SERIALIZED',len(found),flush=True)
    if not found:
        for item in allfiles[:12]:print('MISSING',item,flush=True)
    rec={}
    for file in found:
        try:
            data=json.loads(file.read_text("utf8"))["Data"]["RootChunk"]
            lays=data.get('layers',[])
            rec[file.stem.replace(".mlsetup","")]=[{
                "material":x.get('material',{}).get('DepotPath',{}).get('$value'),
                "tile":x.get('matTile'),"opacity":x.get('opacity'),
                "colorScale":x.get('colorScale',{}).get('$value')} for x in lays]
        except Exception as e:print('PARSE_ERR',file.name,str(e))
    (WORK/"source_setup_layers.json").write_text(
        json.dumps(rec,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    print('LAYER_CONFIGS',len(rec),flush=True)
if __name__=='__main__':main()

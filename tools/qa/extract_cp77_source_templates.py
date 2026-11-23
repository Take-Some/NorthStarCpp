#!/usr/bin/env python3
from pathlib import Path
import re,json,os,subprocess
ROOT=Path(__file__).resolve().parents[2]
WORK=ROOT/"out/qa/cp77_real_variants"
CLI=ROOT.parent/"Tools/third_party/WolvenKitCLI/10.0.0-beta.1/WolvenKit.CLI.exe"
GAME=Path(r"C:\Games\Cyberpunk 2077")
DOT=r"C:\Games\UE_5.8\Engine\Binaries\ThirdParty\DotNet\10.0\win-x64"
WANTED=('default','ml_l1_004_ma_pants__sweatpants',
'ml_l1_063_pwa_pants__leather','ml_s1_027_wa_shoe__heel_pointy',
'ml_s1_066_ma_boot__bovver','ml_t1_007_ma_shirt__lumberjack',
'ml_t1_019_wa_tshirt__short','ml_t1_074_wa_tank__torn_shirt_grey_',
'ml_t2_088_wa_jacket__rogue','ml_t2_098_wa_jacket__bomber_jacket',
'ml_t2_120_wa_jacket__suit_01',
'ml_i1_090_wa_full__jewlery','ml_i1_075_wa_neck__scarf_rogue',
'ml_i1_020_wa_neck__goggles','ml_h1_070_ma_mask__glasses1',
 'ml_h1_002_ma_hat__headcap',
'ml_t1_102_ma_shirt__vest',
'ml_t1_094_wa_shirt__scientist',
'ml_misty_shirt',
'ml_t2_140_pwa_jacket__leather',
'ml_t1_082_wa_tank__casual')
def run(cmd,log,env):
    with log.open("wb") as file:
        p=subprocess.run([str(CLI),*cmd],cwd=CLI.parent,env=env,
                         stdout=file,stderr=subprocess.STDOUT,timeout=80)
    print("STEP",cmd[0],"RC",p.returncode,"LOG",log,flush=True)
    if p.returncode:
        print(log.read_text("utf8",errors="replace")[-900:])
    return p.returncode
def main():
    data=json.loads((WORK/"source_setup_layers.json").read_text("utf8"))
    src=sorted({d[0]["material"] for k in WANTED if (d:=data.get(k))})
    wanted=[Path(x.replace("\\","/")).name for x in src]
    rx="(?:"+"|".join(re.escape(x) for x in wanted)+")$"
    env=os.environ.copy()
    env["DOTNET_ROOT"]=DOT;env["DOTNET_ROOT_X64"]=DOT
    files=WORK/"templates_depot"
    output=WORK/"templates_json"
    files.mkdir(exist_ok=True);output.mkdir(exist_ok=True)
    run(["extract",str(GAME/"archive/pc/content"),"-o",str(files),"-r",rx],
        WORK/"template_extract.log",env)
    run(["convert","serialize",str(files),"-o",str(output),"-w","*.mltemplate"],
        WORK/"template_serialize.log",env)
    found=list(output.rglob("*.mltemplate.json"))
    print('EXPECTED',len(wanted),'FOUND_JSON',len(found),
          'NAMES',[f.name for f in found],flush=True)
if __name__=="__main__":main()

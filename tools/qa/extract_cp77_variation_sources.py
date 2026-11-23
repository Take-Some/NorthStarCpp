#!/usr/bin/env python3
"""Extract original CP2077 high-LOD female modular meshes for NorthStar.

Runs local WolvenKit (read-only game archives) into private QA staging, with
explicit filename allowlist; exports GLB with original joints/UVs and CR2W JSON.
"""
from __future__ import annotations
import os,re,json,subprocess,hashlib
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
STAGE=ROOT/"out/qa/cp77_real_variants"
GAME=Path(r"C:\Games\Cyberpunk 2077")
CLI=ROOT.parent/"Tools/third_party/WolvenKitCLI/10.0.0-beta.1/WolvenKit.CLI.exe"
DOTNET=Path(r"C:\Games\UE_5.8\Engine\Binaries\ThirdParty\DotNet\10.0\win-x64")
SOURCE_NAMES={
    "business_shirt":"t1_035_wa_shirt__suit.mesh",
    "casual_tee":"t1_019_wa_tshirt__short.mesh",
    "workwear_shirt":"t1_007_wa_shirt__lumberjack.mesh",
    "punk_torn":"t1_074_waf_tank__torn_shirt.mesh",
    "business_jacket":"t2_120_wa_jacket__suit_01.mesh",
    "street_jacket":"t2_088_wa_jacket__rogue.mesh",
    "punk_bomber":"t2_098_wa_jacket__bomber_jacket.mesh",
    "street_pants":"l1_004_wa_pants__sweatpants.mesh",
    "punk_pants":"l1_063_pwa_pants__leather.mesh",
    "business_shoes":"s1_027_wa_shoe__heel_pointy.mesh",
    "street_boots":"s1_066_wa_boot__bovver.mesh",
    "pixie_hair":"hh_040_wa__pixie_bob.mesh",
    "corporate_hair":"hh_088_waf__corpo_bob.mesh",
    "street_head":"h0_048_wa_b__older.mesh",
    "business_head":"h0_711_wa_c__middle.mesh",
    "female_average_body_hql":"t0_000_wa_base__full_hql.mesh",
    # Original accessories are separate source skinned meshes. Retain their
    # geometry and bind/UV/appearance provenance for modular wardrobe sets.
    "necklace_valentino":"i1_090_wa_full__jewlery_necklace_02.mesh",
    "scarf_rogue":"i1_075_wa_neck__scarf_rogue.mesh",
    "goggles_nomad":"i1_020_pwa_neck__goggles.mesh",
    "glasses_holo":"h1_070_wa_mask__holo_projector.mesh",
    "earring_stud":"i1_011_pwa_c__young_714_earring_01.mesh",
    "cap_player":"h1_002_pwa_hat__headcap.mesh",
    "beanie_urban":"h1_003_wa_hat__beanie_hh_01.mesh",
    "baseball_cap":"h1_011_wa_hat__baseball_back_hh_01.mesh",
    "vest_formal":"t1_102_wa_shirt__vest.mesh",
    "shirt_scientist":"t1_094_wa_shirt__scientist.mesh",
    "shirt_misty":"t1_084_wa_shirt__misty.mesh",
    "jacket_leather":"t2_140_pwa_jacket__leather.mesh",
    "top_casual":"t1_082_wa_tank__casual.mesh",
}
def main():
    if not CLI.is_file() or not (GAME/"archive/pc/content/basegame_4_appearance.archive").is_file():
        raise FileNotFoundError("WolvenKit or original game archives not accessible")
    env=os.environ.copy()
    env["DOTNET_ROOT"]=str(DOTNET)
    env["DOTNET_ROOT_X64"]=str(DOTNET)
    STAGE.mkdir(parents=True,exist_ok=True)
    raw=STAGE/"raw_varied"
    out=STAGE/"extracted_varied"
    raw.mkdir(parents=True,exist_ok=True)
    out.mkdir(parents=True,exist_ok=True)
    # Anchored names avoid extracting large geometry accidentally.
    pattern="(?:"+"|".join(re.escape(s) for s in SOURCE_NAMES.values())+")$"
    cmd=[str(CLI),"uncook",
         str(GAME/"archive/pc/content/basegame_4_appearance.archive"),
         "--outpath",str(out),"--raw",str(raw),
         "--gamepath",str(GAME),"--regex",pattern,
         "--mesh-export-type","MeshOnly","--mesh-export-lod-filter"]
    log=STAGE/"source_mesh_uncook.log"
    with log.open("wb") as fd:
        result=subprocess.run(cmd,cwd=CLI.parent,env=env,stdout=fd,
                              stderr=subprocess.STDOUT,timeout=100)
    raw_results={}
    for tag,name in SOURCE_NAMES.items():
        files=list(raw.rglob(name.replace(".mesh",".glb")))
        extracted=list(out.rglob(name))
        raw_results[tag]={
            "source":name,
            "glb":[{"path":str(x),"bytes":x.stat().st_size,
                    "sha256":hashlib.sha256(x.read_bytes()).hexdigest()} for x in files],
            "mesh":[{"path":str(x),"bytes":x.stat().st_size} for x in extracted],
        }
        print(tag, 'GLB',len(files),'mesh',len(extracted),
              'bytes',files[0].stat().st_size if files else 0,flush=True)
    (STAGE/"source_inventory.json").write_text(
        json.dumps({"return_code":result.returncode,"source_items":raw_results},
                   indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    print('RESULT',result.returncode,'GLB_TOTAL',
          sum(len(v["glb"]) for v in raw_results.values()),flush=True)
    lines=log.read_text("utf8",errors="replace").splitlines()
    print('WARNINGS',*[x[:250] for x in lines if
                       'Error' in x or 'Warning' in x][-14:],sep="\n")
if __name__=="__main__":
    main()

#!/usr/bin/env python3
"""Recover original .anims clips referenced by source RED4 entity templates."""
import hashlib,json,os,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.extract_cp77_by_hash import fnv1a64
TOOLS=ROOT.parent/"Tools/third_party/WolvenKitCLI"
CLI=TOOLS/"10.0.0-beta.1/WolvenKit.CLI.exe"
DOTNET=TOOLS/"dotnet10"
ARCHIVE=Path(r"C:\Games\Cyberpunk 2077\archive\pc\content\basegame_4_animation.archive")
DEST=ROOT/"out/qa/vehicle_red4_original/raw"
FILES=(r"base\animations\vehicle\special\v_mahir_mt28_coach\v_mahir_mt28_coach.anims",
       r"base\animations\vehicle\standard\vehicle\v_standard25_mahir_supron.anims")
def run():
    DEST.mkdir(parents=True,exist_ok=True)
    missing=[ref for ref in FILES if not (DEST/Path(ref)).is_file()]
    if missing:
        hashes=DEST.parent/"requested_animation_hashes.txt"
        hashes.write_text("\n".join(str(fnv1a64(p)) for p in missing)+"\n","ascii")
        env=os.environ.copy()
        env["DOTNET_ROOT"]=env["DOTNET_ROOT_X64"]=str(DOTNET)
        cmd=[str(CLI),"unbundle","-p",str(ARCHIVE),
             "-o",str(DEST),"--hash",str(hashes),"-v","Quiet"]
        job=subprocess.run(cmd,env=env,capture_output=True,text=True,timeout=90)
        if job.returncode:
            raise RuntimeError("WolvenKit unbundle failed: "+job.stderr[-700:])
    rows=[]
    for ref in FILES:
        file=DEST/Path(ref)
        rows.append({"sourceDepotPath":ref,"present":file.is_file(),
             "bytes":file.stat().st_size if file.is_file() else 0,
             "sha256":hashlib.sha256(file.read_bytes()).hexdigest() if file.is_file() else None,
             "runtimePlaybackImplemented":False})
    report={"schema":"northstar.vehicle.red4-original-animation-source.v1",
            "archiveModified":False,"sources":rows,
            "allRecovered":all(v["present"] for v in rows)}
    out=ROOT/"out/qa/vehicle_red4_original/animations_report.json"
    out.write_text(json.dumps(report,indent=2)+"\n","utf8")
    print(json.dumps(report,indent=2))
    return report
if __name__=="__main__":run()

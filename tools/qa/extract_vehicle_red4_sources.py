#!/usr/bin/env python3
"""Extract exact, named RED4 vehicle resources from the installed original archives.

Original archives read-only. All output stays under out/qa/vehicle_red4_original;
no game assets or currently playable nvehicle models are replaced.
"""
from __future__ import annotations
import argparse,hashlib,json,os,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.extract_cp77_by_hash import fnv1a64
TOOLS=ROOT.parent/"Tools/third_party/WolvenKitCLI"
CLI=TOOLS/"10.0.0-beta.1/WolvenKit.CLI.exe"
DOTNET=TOOLS/"dotnet10"
ARCHIVE=Path(r"C:\Games\Cyberpunk 2077\archive\pc\content\basegame_4_appearance.archive")
OUT=ROOT/"out/qa/vehicle_red4_original"
MT=r"base\vehicles\special\v_mahir_mt28_coach"
SU=r"base\vehicles\standard\v_standard25_mahir_supron"
REQUESTS={
 "mt28_root":r"base\vehicles\special\v_mahir_mt28_coach_basic_01.ent",
 "mt28_rig":MT+r"\rig\v_mahir_mt28_coach_01__basic_01.rig",
 "mt28_base_rig":r"base\vehicles\base_rig\v_base_x8_690_200_50\v_base_x8_690_200_50.rig",
 "mt28_body":MT+r"\entities\v_mahir_mt28_coach__ext01_body_01.ent",
 "mt28_doors":MT+r"\entities\v_mahir_mt28_coach__ext01_doors_01.ent",
 "mt28_slots":MT+r"\entities\mt28_coach_vehicle_slots.ent",
 "mt28_wheel":MT+r"\entities\v_mahir_mt28_coach__ext01_wheel_fl_a_01.ent",
 "mt28_physics":MT+r"\entities\meshes\v_mahir_mt28_coach_interaction_collider.phys",
 "supron_root":r"base\vehicles\standard\v_standard25_mahir_supron_01__basic_01.ent",
 "supron_base_rig":r"base\vehicles\base_rig\v_base_x4_262_146_40\v_base_x4_262_146_40.rig",
 "supron_rig":SU+r"\rig\v_standard25_mahir_supron_01__basic_01.rig",
 "supron_anim":SU+r"\rig\v_standard25_mahir_supron_01__basic_01_anim_graph.animgraph",
 "supron_body":SU+r"\entities\v_standard25_mahir_supron__ext01_body_01.ent",
 "supron_door_fl":SU+r"\entities\v_standard25_mahir_supron__ext01_door_fl_01.ent",
 "supron_door_fr":SU+r"\entities\v_standard25_mahir_supron__ext01_door_fr_01.ent",
 "supron_wheel":SU+r"\entities\v_standard25_mahir_supron__ext01_wheel_fl_01.ent",
 "supron_physics":SU+r"\entities\meshes\v_standard25_mahir_supron__ext01_door_interaction_collider_01.phys"
}
def run(apply):
    OUT.mkdir(parents=True,exist_ok=True)
    rows={}
    for name,ref in REQUESTS.items():
        path=OUT/"raw"/Path(ref)
        converted=path.with_suffix(path.suffix+".json")
        rows[name]={"depotPath":ref,"fnv1a64":fnv1a64(ref),
            "raw":str(path),"json":str(converted),
            "rawPresent":path.is_file(),"jsonPresent":converted.is_file()}
    commands=[]
    missing=[r for r in rows.values() if not r["rawPresent"]]
    if apply and missing:
        if not CLI.is_file() or not (DOTNET/"dotnet.exe").is_file() or not ARCHIVE.is_file():
            raise FileNotFoundError("WolvenKit, local .NET or source archive unavailable")
        hashes=OUT/"requested_file_hashes.txt"
        hashes.write_text("\n".join(str(r["fnv1a64"]) for r in missing)+"\n","ascii")
        env=os.environ.copy()
        env["DOTNET_ROOT"]=env["DOTNET_ROOT_X64"]=str(DOTNET)
        cmd=[str(CLI),"unbundle","-p",str(ARCHIVE),"-o",str(OUT/"raw"),
             "--hash",str(hashes),"-v","Quiet"]
        proc=subprocess.run(cmd,env=env,cwd=ROOT,capture_output=True,
                            encoding="utf8",errors="replace",timeout=160)
        commands.append({"command":"unbundle","exitCode":proc.returncode,
                         "stderr":proc.stderr[-1200:],
                         "stdout":proc.stdout[-1000:]})
        if proc.returncode!=0:raise RuntimeError("WolvenKit unbundle failed")
    if apply and CLI.is_file():
        env=os.environ.copy()
        env["DOTNET_ROOT"]=env["DOTNET_ROOT_X64"]=str(DOTNET)
        cmd=[str(CLI),"convert","s",str(OUT/"raw"),"-r",
             r"\.(ent|rig|animgraph)$","-v","Quiet"]
        proc=subprocess.run(cmd,env=env,cwd=ROOT,capture_output=True,
                            encoding="utf8",errors="replace",timeout=120)
        commands.append({"command":"convert","exitCode":proc.returncode,
                         "stderr":proc.stderr[-1200:],
                         "stdout":proc.stdout[-1000:]})
    for row in rows.values():
        raw=Path(row["raw"]);js=Path(row["json"])
        row["rawPresent"]=raw.is_file()
        row["jsonPresent"]=js.is_file()
        row["sha256"]=hashlib.sha256(raw.read_bytes()).hexdigest() if raw.is_file() else None
        row["jsonSHA256"]=hashlib.sha256(js.read_bytes()).hexdigest() if js.is_file() else None
    result={"schema":"northstar.vehicle.original-red4-extraction.v1",
       "sourceArchive":str(ARCHIVE),"sourceArchiveModified":False,
       "resources":rows,"commands":commands,
       "allRawRecovered":all(r["rawPresent"] for r in rows.values()),
       "allJSONDecoded":all(r["jsonPresent"] for r in rows.values())}
    (OUT/"extraction_report.json").write_text(json.dumps(result,indent=2)+"\n","utf8")
    print(json.dumps({"sourceArchive":ARCHIVE.name,
      "rawRecovered":sum(r["rawPresent"] for r in rows.values()),
      "jsonDecoded":sum(r["jsonPresent"] for r in rows.values()),
      "total":len(rows),"commands":commands},indent=2))
    return result
if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    run(args.apply)

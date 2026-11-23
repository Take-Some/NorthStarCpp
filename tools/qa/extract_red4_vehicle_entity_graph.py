#!/usr/bin/env python3
"""Recover complete original vehicle .ent subgraph from owned RED4 archive.

Source game read-only, results under out/qa, no direct runtime injection.
"""
import json,os,hashlib,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.extract_cp77_by_hash import fnv1a64
BASE=ROOT.parent/"Tools/third_party/WolvenKitCLI"
CLI=BASE/"10.0.0-beta.1/WolvenKit.CLI.exe"
DOTNET=BASE/"dotnet10"
ARCHIVE=Path(r"C:\Games\Cyberpunk 2077\archive\pc\content\basegame_4_appearance.archive")
OUT=ROOT/"out/qa/vehicle_red4_original"
PREFIX={
 "mt28":r"base\vehicles\special\v_mahir_mt28_coach\entities",
 "supron":r"base\vehicles\standard\v_standard25_mahir_supron\entities",
}
def env():
    settings=os.environ.copy()
    settings["DOTNET_ROOT"]=settings["DOTNET_ROOT_X64"]=str(DOTNET)
    return settings
def run_cli(args,timeout):
    p=subprocess.run([str(CLI),*args],cwd=ROOT,env=env(),
      capture_output=True,text=True,encoding="utf8",errors="replace",timeout=timeout)
    if p.returncode:raise RuntimeError("WolvenKit failed: "+p.stderr[-1100:])
    return p.stdout
def run():
    paths={}
    for key,prefix in PREFIX.items():
        names=run_cli(["archive",str(ARCHIVE),"--pattern",
          "*"+("mt28*" if key=="mt28" else "supron*"),"--list","-v","Quiet"],65)
        picks=sorted(set(l.strip() for l in names.splitlines()
           if l.lower().startswith(prefix.lower()) and l.lower().endswith(".ent")))
        if not picks:raise ValueError("No source ent records for "+key)
        paths[key]=picks
    wanted=sorted(set(p for entries in paths.values() for p in entries))
    target=OUT/"raw"
    missing=[p for p in wanted if not (target/Path(p)).is_file()]
    if missing:
        hashes=OUT/"vehicle_entity_graph_hashes.txt"
        hashes.write_text("\n".join(str(fnv1a64(p)) for p in missing)+"\n","ascii")
        run_cli(["unbundle","-p",str(ARCHIVE),"-o",str(target),
                 "--hash",str(hashes),"-v","Quiet"],120)
    run_cli(["convert","s",str(target),"-r",r"\.ent$","-v","Quiet"],100)
    result={}
    for vehicle,values in paths.items():
        rows=[]
        for p in values:
            raw=target/Path(p)
            decoded=raw.with_suffix(".ent.json")
            rows.append({"sourceDepotPath":p,"raw":str(raw),"json":str(decoded),
              "rawSHA256":hashlib.sha256(raw.read_bytes()).hexdigest() if raw.is_file() else None,
              "decoded":decoded.is_file()})
        result[vehicle]=rows
    report={"schema":"northstar.vehicle.original-entity-graph.v1",
       "archiveModified":False,"vehicleEntities":result,
       "allDecoded":all(x["decoded"] for a in result.values() for x in a)}
    dest=OUT/"entity_graph_report.json"
    dest.write_text(json.dumps(report,indent=2)+"\n","utf8")
    print(json.dumps({k:{"entities":len(v),"decoded":sum(x["decoded"] for x in v)}
           for k,v in result.items()},indent=2))
    return report
if __name__=="__main__":run()

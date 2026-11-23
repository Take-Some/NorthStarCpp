#!/usr/bin/env python3
"""Verify an actual NorthStar vehicle-lab Player launch/capture log.

This checks startup and captured image integrity, NOT motion/damage or
pixel parity against Cyberpunk 2077.
"""
from __future__ import annotations
import hashlib,json,re,struct
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
DOCS=ROOT.parent/"Projects/VehicleSystemsTest/docs"
FRAME=DOCS/"render_qa.png"
LOG=DOCS/"render_qa.log"
RE_RIG=re.compile(r'rig=(vehicles/[^\s]+\.nvehicle) wheels=(\d+) seats=(\d+) contact=(\w+)')
RE_ID=re.compile(r'identity model=(.+?) manufacturer=(.+?) class=(\w+)$')
def run():
    raw=FRAME.read_bytes()
    if raw[:8]!=b"\x89PNG\r\n\x1a\n" or raw[12:16]!=b"IHDR":
        raise ValueError("Player capture is not PNG")
    width,height=struct.unpack_from(">II",raw,16)
    if not 640<=width<=7680 or not 400<=height<=4320 or len(raw)<20000:
        raise ValueError("Invalid/empty Player capture")
    log=LOG.read_text("utf8",errors="replace")
    lines=log.splitlines()
    rigs=[]
    identities=[]
    for line in lines:
        match=RE_RIG.search(line)
        if match:rigs.append({"rig":match.group(1),"wheels":int(match.group(2)),
                               "seats":int(match.group(3)),"contact":match.group(4)})
        identity=RE_ID.search(line)
        if identity:identities.append({"model":identity.group(1),
              "manufacturer":identity.group(2),"vehicleClass":identity.group(3)})
    expected={"vehicles/lab_mt28.nvehicle":(8,21),
              "vehicles/lab_car.nvehicle":(4,2),
              "vehicles/scout_01.nvehicle":(4,2)}
    actual={x["rig"]:(x["wheels"],x["seats"]) for x in rigs}
    if len(actual)!=len(rigs):raise ValueError("Duplicate runtime vehicle rig")
    blockers=[]
    dependencies=[ROOT.parent/"Projects/VehicleSystemsTest/assets/scripts/main.js",
       *(ROOT.parent/"Projects/VehicleSystemsTest/assets/vehicles"/Path(ref).name
         for ref in expected)]
    newest=max(x.stat().st_mtime for x in dependencies)
    if FRAME.stat().st_mtime<newest or LOG.stat().st_mtime<newest:
        blockers.append("player_capture_or_log_stale")
    if any(actual.get(name)!=size for name,size in expected.items()):
        blockers.append("vehicle_rig_missing_or_wrong_capacity")
    if not any("[VehicleLab] Roadlands ready" in line for line in lines):
        blockers.append("vehicle_lab_ready_not_confirmed")
    fatal=[line for line in lines if "[ERROR]" in line or "[FATAL]" in line]
    if fatal:blockers.append("player_errors_or_fatals")
    warnings=[line for line in lines if "[WARN]" in line]
    result={"schema":"northstar.vehicle.player-capture-qa.v1",
         "status":"PASS" if not blockers else "BLOCKED",
         "frame":{"path":str(FRAME),"width":width,"height":height,
                  "bytes":len(raw),"sha256":hashlib.sha256(raw).hexdigest()},
         "runtimeRigs":rigs,"runtimeIdentities":identities,
         "readyConfirmed":not "vehicle_lab_ready_not_confirmed" in blockers,
         "startupErrors":fatal,"startupWarnings":warnings,
         "blockers":blockers,
         "gameplayDriveBrakeTurnMeasured":False,
         "workingDoorAnimationVerified":False,
         "damageCollisionQACompleted":False,
         "originalGPUReferenceParityVerified":False}
    return result
if __name__=="__main__":
    result=run()
    out=ROOT/"out/qa/vehicle_player_capture_audit.json"
    out.parent.mkdir(parents=True,exist_ok=True)
    out.write_text(json.dumps(result,indent=2,ensure_ascii=False)+"\n","utf8")
    print(json.dumps({"status":result["status"],
       "frame":{k:result["frame"][k] for k in ("width","height","bytes")},
       "runtimeRigs":result["runtimeRigs"],
       "warnings":len(result["startupWarnings"]),"errors":len(result["startupErrors"]),
       "blockers":result["blockers"]},indent=2))

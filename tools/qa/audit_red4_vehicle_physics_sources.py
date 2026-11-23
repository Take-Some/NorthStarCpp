#!/usr/bin/env python3
"""Audit original RED4 collision and physics provenance; do not invent handling."""
import hashlib,json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
SOURCES=ROOT/"out/qa/vehicle_red4_original"
GAME=Path(r"C:\Games\Cyberpunk 2077")
TWEAKDB=GAME/"r6/cache/tweakdb.bin"
def digest(path):
    with path.open("rb") as f:return hashlib.file_digest(f,"sha256").hexdigest()
def read(key,inventory):
    return json.loads(Path(inventory[key]["json"]).read_text("utf8"))["Data"]["RootChunk"]
def run():
    original=json.loads((SOURCES/"extraction_report.json").read_text("utf8"))["resources"]
    vehicles={}
    for name in ("mt28","supron"):
        root=read(name+"_root",original)
        chassis=[c for c in root["components"] if c.get("$type")=="vehicleChassisComponent"]
        if len(chassis)!=1:raise ValueError("Ambiguous source chassis")
        ref=chassis[0]["collisionResource"]["DepotPath"]["$value"]
        downloaded=original[name+"_physics"]
        phys=Path(downloaded["raw"])
        if not phys.is_file() or ref!=downloaded["depotPath"]:
            raise ValueError("Source RED4 collider missing or reference mismatch")
        if digest(phys)!=downloaded["sha256"]:
            raise ValueError("Original collider hash mismatch")
        source_data=json.loads((ROOT.parent/"Projects/VehicleSystemsTest/assets/vehicles"/
                               ("mahir_"+name+".red4-rig.json")).read_text("utf8"))
        suspensions=source_data.get("originalSuspensionJointNames",[])
        vehicles[name]={"sourceChassisCollisionDepotPath":ref,
          "collisionResourceSHA256":digest(phys),
          "collisionSourceBytes":phys.stat().st_size,
          "originalSuspensionJointCount":len(suspensions),
          "originalSuspensionJoints":suspensions,
          "sourceChassisComponentTransform":chassis[0].get("localTransform"),
          "originalChassisCollisionImportToJoltVerified":False,
          "originalSourceMassVerified":False,
          "originalEngineTorqueCurveVerified":False,
          "originalGearRatiosVerified":False,
          "originalSuspensionSpringRateVerified":False,
          "originalSuspensionDampingVerified":False,
          "sourceRigAndCollisionPresent":True}
    source_db={"path":str(TWEAKDB),"present":TWEAKDB.is_file(),
         "sha256":digest(TWEAKDB) if TWEAKDB.is_file() else None,
         "recordsDecodedForVehicleHandling":False}
    return {"schema":"northstar.vehicle.red4-physics-source-provenance.v1",
        "sourceGameArchivesModified":False,
        "status":"BLOCKED_ORIGINAL_HANDLING_MISSING",
        "vehicles":vehicles,"tweakdb":source_db,
        "requirements":["Decode source vehicle handling/physics TweakDB records",
                        "Verify original physics shapes and collision filters",
                        "Map source spring/damper/COM/powertrain to NorthStar Jolt ABI"]}
if __name__=="__main__":
    result=run()
    path=ROOT/"out/qa/vehicle_red4_handling_provenance.json"
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_text(json.dumps(result,indent=2)+"\n","utf8")
    print(json.dumps({"status":result["status"],
        "tweakdbPresent":result["tweakdb"]["present"],
        "vehicles":{k:{"originalSuspensionJoints":v["originalSuspensionJointCount"],
             "collisionSourceBytes":v["collisionSourceBytes"],
             "sourcePhysicsShapePresent":v["sourceRigAndCollisionPresent"]}
             for k,v in result["vehicles"].items()}},indent=2))

#!/usr/bin/env python3
"""Apply only X/Z wheel mount corrections backed by extracted original RED4 rigs.

Never change Y (runtime vertical datum), tire radius, mass, spring, damper,
drive, brake, engine torque, vehicle seats, or original source files.
"""
from __future__ import annotations
import argparse,hashlib,json,os,re,xml.etree.ElementTree as ET
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
BASE=ROOT.parent/"Projects/VehicleSystemsTest/assets"
REPORT=ROOT/"out/qa/red4_vehicle_mounts_apply.json"
BACKUP=ROOT/"out/qa/red4_vehicle_mount_backups"
SU=BASE/"vehicles/mahir_supron.red4-rig.json"
MT=BASE/"vehicles/mahir_mt28.red4-rig.json"
RIG=BASE/"vehicles/lab_car.nvehicle"
SCRIPT=BASE/"scripts/main.js"
WHEEL_PATTERN=re.compile(r'<Wheel\s+[^>]*\/>')
COORD_PATTERN={name:re.compile(r'\b'+name+r'="([^"]+)"') for name in ("x","z")}
def read_source(path):
    doc=json.loads(path.read_text("utf8"))
    expected=doc["sourceJSONSHA256"]
    original=ROOT/"out/qa/vehicle_red4_original/extraction_report.json"
    inventory=json.loads(original.read_text("utf8"))["resources"]
    key="supron_rig" if doc["vehicle"]=="supron" else "mt28_rig"
    data=Path(inventory[key]["json"]).read_bytes()
    if hashlib.sha256(data).hexdigest()!=expected:
        raise ValueError("Original RED4 source rig JSON changed")
    return doc
def fmt(x):
    return format(x,'.8g')
def prepare():
    source=read_source(SU)
    mt28=read_source(MT)
    orig=RIG.read_text("utf8")
    pattern=WHEEL_PATTERN
    wheels=list(pattern.finditer(orig))
    if len(wheels)!=4 or len(source["wheelMounts"])!=4:
        raise ValueError("Unexpected Supron wheel count")
    updates=[]
    adjusted=orig
    for i,m in reversed(list(enumerate(wheels))):
        text=m.group(0)
        desired=source["wheelMounts"][i]["northstarXZ"]
        old=[float(COORD_PATTERN[key].search(text).group(1)) for key in ("x","z")]
        baseline=[(-.77,1.27),(.77,1.27),(-.77,-1.27),(.77,-1.27)][i]
        if max(abs(old[k]-baseline[k]) for k in range(2))>1e-5 and max(
              abs(old[k]-desired[k]) for k in range(2))>1e-5:
            raise ValueError("User-authored wheel mount differs from known QA/source values")
        changed=text
        for axis,val in zip(("x","z"),desired):
            changed=COORD_PATTERN[axis].sub(axis+'="'+fmt(val)+'"',changed,count=1)
        adjusted=adjusted[:m.start()]+changed+adjusted[m.end():]
        updates.append({"wheel":i,"oldXZ":old,"sourceXZ":desired})
    script=SCRIPT.read_text("utf8")
    match=re.search(r'(car:\s*\{[^}]*wheelbase:\s*)([0-9.]+)',script)
    if not match:raise ValueError("Car wheelbase field not found")
    oldbase=float(match.group(2))
    newbase=abs(source["wheelMounts"][0]["northstarXZ"][1]-
                source["wheelMounts"][2]["northstarXZ"][1])
    if abs(oldbase-2.65)>0.0001 and abs(oldbase-newbase)>0.0001:
        raise ValueError("User-authored wheelbase differs from expected baseline")
    changedscript=script[:match.start(2)]+fmt(newbase)+script[match.end(2):]
    mt=ET.parse(BASE/"vehicles/lab_mt28.nvehicle").getroot()
    for wheel,spec in zip(mt.findall("Wheel"),mt28["wheelMounts"]):
        if max(abs(float(wheel.get(k))-spec["northstarXZ"][n])
               for n,k in enumerate(("x","z")))>0.001:
            raise ValueError("MT28 source X/Z regression")
    if len(mt.findall("Wheel"))!=8:raise ValueError("Wrong MT28 wheel count")
    return [(RIG,orig.encode("utf8"),adjusted.encode("utf8")),
            (SCRIPT,script.encode("utf8"),changedscript.encode("utf8"))],updates,newbase
def run(apply):
    changes,details,newbase=prepare()
    changed=sum(before!=after for _,before,after in changes)
    if apply:
        BACKUP.mkdir(parents=True,exist_ok=True)
        for path,before,after in changes:
            if before==after:continue
            key=hashlib.sha256(before).hexdigest()[:16]
            backup=BACKUP/(path.name+"-"+key+".backup")
            if backup.exists() and backup.read_bytes()!=before:
                raise ValueError("Backup collision")
            if not backup.exists():backup.write_bytes(before)
            stage=path.with_name(path.name+".red4_mounts_pending")
            if stage.exists():raise FileExistsError(stage)
            try:
                stage.write_bytes(after)
                if stage.read_bytes()!=after:raise IOError("Mount update write mismatch")
                os.replace(stage,path)
            finally:
                stage.unlink(missing_ok=True)
    report={"schema":"northstar.vehicle.red4-source-mounts.v1",
      "applied":apply,"changedFiles":changed,"supronSourceWheelbaseMetres":newbase,
      "supronWheels":sorted(details,key=lambda x:x["wheel"]),
      "mt28SourceWheelXZValidated":True,
      "RED4SourceRigSHA256Validated":True,
      "runtimeWheelHeightPreserved":True,
      "originalMassSpringDamperTorqueNotVerified":True}
    REPORT.parent.mkdir(parents=True,exist_ok=True)
    REPORT.write_text(json.dumps(report,indent=2)+"\n","utf8")
    print(json.dumps(report,indent=2))
    return report
if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    run(args.apply)

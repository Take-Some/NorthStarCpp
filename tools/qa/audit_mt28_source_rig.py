"""MT28 source joint positions vs NorthStar authored wheel mounts."""
import hashlib,json,math,re
from pathlib import Path
import xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parents[2]
BASE=ROOT.parent/"Projects/VehicleSystemsTest/assets"
MODELS=BASE/"models/mahir_mt28"
CHASSIS=MODELS/"v_mahir_mt28_coach__ext01_chassis_01.skeleton.ymt"
DOORS=MODELS/"v_mahir_mt28_coach__ext01_doors.skeleton.ymt"
NAMES=("wheel_front_left","wheel_front_left_b","wheel_back_left_b","wheel_back_left",
       "wheel_front_right","wheel_front_right_b","wheel_back_right_b","wheel_back_right")
def joints(path):
    root=ET.parse(path).getroot()
    if root.tag!="Skeleton":raise ValueError("Unexpected skeleton")
    out={}
    for node in root.findall("Joint"):
        name=node.attrib["name"]
        if name in out:raise ValueError("Duplicate joint")
        pose=[float(node.attrib[k]) for k in ("tx","ty","tz","qx","qy","qz","qw")]
        if not all(math.isfinite(x) for x in pose):raise ValueError("Bad joint")
        out[name]={"position":pose[:3],"quaternion":pose[3:],
                   "parent":int(node.get("parent_index"))}
    return out
def run():
    source=joints(CHASSIS)
    doors=joints(DOORS)
    root=ET.parse(BASE/"vehicles/lab_mt28.nvehicle").getroot()
    wheels=root.findall("Wheel")
    if len(wheels)!=len(NAMES):raise ValueError("Unexpected MT28 wheel count")
    rows=[]
    for index,(name,wheel) in enumerate(zip(NAMES,wheels)):
        pos=source[name]["position"]
        mapped=(pos[0],-pos[2])
        actual=(float(wheel.attrib["x"]),float(wheel.attrib["z"]))
        diff=math.dist(mapped,actual)
        rows.append({"wheel":index,"joint":name,"sourceXYZ":pos,
                     "mappedXZ":mapped,"rigXZ":actual,"errorMetres":diff,
                     "matched":diff<0.001})
    distance=abs(source["wheel_front_left"]["position"][2]-
                 source["wheel_back_left"]["position"][2])
    script=(BASE/"scripts/main.js").read_text("utf8")
    match=re.search(r'bus:\s*\{[^}]+wheelbase:\s*([0-9.]+)',script)
    if not match:raise ValueError("Bus wheelbase setting not found")
    authored=float(match.group(1))
    return {"schema":"northstar.vehicle.mt28.source-joint-qa.v1",
      "sourceChassisSHA256":hashlib.sha256(CHASSIS.read_bytes()).hexdigest(),
      "sourceDoorSkeletonSHA256":hashlib.sha256(DOORS.read_bytes()).hexdigest(),
      "sourceChassisJointCount":len(source),"sourceDoorJointCount":len(doors),
      "originalArchiveIdentityVerified":False,
      "sourceToNorthStarAxisMap":{"x":"x","z":"-z","y":"unverified"},
      "sourceWheelbaseMetres":distance,"gameWheelbaseMetres":authored,
      "wheelbaseErrorMetres":abs(distance-authored),
      "wheelbaseMatchesSource":abs(distance-authored)<0.005,
      "wheelXZMatchesSource":all(r["matched"] for r in rows),
      "wheelComparisons":rows,"sourceDoorJoints":doors,
      "runtimeDoorCount":len(root.findall("Door")),
      "doorHierarchyOriginalVerified":False,
      "doorRuntimePoseVerified":False,
      "sourcePowertrainVerified":False}
if __name__=="__main__":
    result=run()
    output=ROOT/"out/qa/mt28_source_rig_audit.json"
    output.parent.mkdir(parents=True,exist_ok=True)
    output.write_text(json.dumps(result,indent=2)+"\n","utf8")
    print(json.dumps({k:v for k,v in result.items() if k in
        ("sourceChassisJointCount","sourceDoorJointCount",
         "sourceWheelbaseMetres","gameWheelbaseMetres",
         "wheelbaseErrorMetres","wheelbaseMatchesSource",
         "wheelXZMatchesSource","runtimeDoorCount")},indent=2))

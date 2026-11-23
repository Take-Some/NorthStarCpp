#!/usr/bin/env python3
"""Reconstruct *original* RED4 vehicle rig hierarchy, poses and entity transforms.

Source: decoded .rig/.ent from original game archive, never inferred GLB parents.
Outputs inert provenance-rich JSON sidecars, plus X/Z mount parity verification.
No fictitious torque, spring constants, door motion curves or world attachments.
"""
from __future__ import annotations
import hashlib,json,math,xml.etree.ElementTree as ET
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
PROJECT=ROOT.parent/"Projects/VehicleSystemsTest/assets"
ORIGINAL=ROOT/"out/qa/vehicle_red4_original/extraction_report.json"
OUT=ROOT/"out/qa/vehicle_red4_rig_reconstruction"
BONES_REQUIRED={
    "mt28":("wheel_front_left","wheel_front_left_b",
      "wheel_back_left_b","wheel_back_left","wheel_front_right",
      "wheel_front_right_b","wheel_back_right_b","wheel_back_right"),
    "supron":("wheel_front_left","wheel_front_right",
      "wheel_back_left","wheel_back_right")}
DOOR_NAMES={
    "mt28":[["door_front_left_b","door_front_left_c","door_front_left_d",
             "door_front_left_e","door_front_left_a"],
            ["door_front_right_b","door_front_right_c","door_front_right_d",
             "door_front_right_e","door_front_right_a"]],
    "supron":[["door_front_left_a"],["door_front_right_a"],
              ["door_back_left_a"],["door_back_right_a"]]}

def quatmul(a,b):
    x,y,z,w=a;X,Y,Z,W=b
    return [w*X+x*W+y*Z-z*Y,
            w*Y-x*Z+y*W+z*X,
            w*Z+x*Y-y*X+z*W,
            w*W-x*X-y*Y-z*Z]

def rotate(q,v):
    x,y,z,w=q
    t=[2*(y*v[2]-z*v[1]),2*(z*v[0]-x*v[2]),2*(x*v[1]-y*v[0])]
    return [v[i]+w*t[i]+[y*t[2]-z*t[1],z*t[0]-x*t[2],x*t[1]-y*t[0]][i]
            for i in range(3)]
def source_vector(data):
    return [float(data[k]) for k in ("X","Y","Z")]
def source_quat(data):
    return [float(data[k]) for k in ("i","j","k","r")]
def normalized(q):
    length=math.sqrt(sum(v*v for v in q))
    if not .9<length<1.1:raise ValueError("Non-normalized RED4 joint quaternion")
    return [v/length for v in q]
def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
def rig(path):
    data=json.loads(path.read_text("utf8"))["Data"]["RootChunk"]
    if data.get("$type")!="animRig":raise ValueError("Expected original RED4 animRig")
    names=data["boneNames"];parents=data["boneParentIndexes"];poses=data["boneTransforms"]
    if not len(names)==len(parents)==len(poses) or len(names)<10:
        raise ValueError("Invalid original RED4 joint streams")
    bones=[]
    for i,(entry,parent,pose) in enumerate(zip(names,parents,poses)):
        name=entry.get("$value")
        if not name or name in (b["name"] for b in bones):
            raise ValueError("Duplicate or missing original RED4 joint")
        if not isinstance(parent,int) or parent>=i or parent<(-1):
            raise ValueError("Invalid original RED4 hierarchy")
        local=source_vector(pose["Translation"])
        scale=source_vector(pose["Scale"])
        q=normalized(source_quat(pose["Rotation"]))
        if not all(map(math.isfinite,local+scale+q)):
            raise ValueError("Nonfinite RED4 transform")
        if parent>=0:
            p=bones[parent]
            xyz=[a+b for a,b in zip(p["globalXYZ"],
                rotate(p["globalQuaternion"],[local[j]*p["globalScale"][j] for j in range(3)]))]
            global_q=normalized(quatmul(p["globalQuaternion"],q))
            global_scale=[p["globalScale"][j]*scale[j] for j in range(3)]
        else:
            xyz=local
            global_q=q
            global_scale=scale
        bones.append({"index":i,"name":name,"parentIndex":parent,
            "parentName":bones[parent]["name"] if parent>=0 else None,
            "localXYZ":local,"localQuaternion":q,"localScale":scale,
            "globalXYZ":xyz,"globalQuaternion":global_q,"globalScale":global_scale})
    return bones

def source_entities(source,keys):
    components=[]
    for key in keys:
        resource=source[key]
        decoded=Path(resource["json"])
        tree=json.loads(decoded.read_text("utf8"))["Data"]["RootChunk"]
        if tree.get("$type")!="entEntityTemplate":
            raise ValueError("Not RED4 entity template: "+key)
        for i,c in enumerate(tree["components"]):
            name=c.get("name")
            if isinstance(name,dict):name=name.get("$value")
            refs={}
            for attr in ("mesh","rig","graph","collisionResource","parentTransform"):
                if attr in c:refs[attr]=c[attr]
            components.append({"resource":key,"index":i,"name":name,
                "componentType":c.get("$type"),
                "originalLocalTransform":c.get("localTransform"),
                "originalReferences":refs})
    return components

def source_animation_metadata(kind,source_rig_depot):
    inventory=ROOT/"out/qa/vehicle_red4_original/animations_report.json"
    if not inventory.is_file():raise FileNotFoundError(inventory)
    records=json.loads(inventory.read_text("utf8"))["sources"]
    tail=("v_mahir_mt28_coach.anims" if kind=="mt28"
          else "v_standard25_mahir_supron.anims")
    rows=[r for r in records if r["sourceDepotPath"].endswith(tail)]
    if len(rows)!=1:raise ValueError("Source RED4 vehicle animation ambiguous")
    row=rows[0]
    path=ROOT/"out/qa/vehicle_red4_original/raw"/Path(row["sourceDepotPath"])
    if sha(path)!=row["sha256"]:raise ValueError("Original RED4 animation changed")
    js=path.with_suffix(".anims.json")
    root=json.loads(js.read_text("utf8"))["Data"]["RootChunk"]
    if root.get("$type")!="animAnimSet":
        raise ValueError("Unexpected source RED4 animation format")
    ref=root.get("rig",{}).get("DepotPath",{}).get("$value")
    if ref!=source_rig_depot:
        raise ValueError("RED4 animation rig path does not match original rig")
    clips={}
    for e in root["animations"]:
        desc=e["Data"]["animation"]["Data"]
        name=desc["name"]["$value"]
        duration=float(desc["duration"])
        if name in clips or not math.isfinite(duration) or duration<=0:
            raise ValueError("Invalid RED4 animation clip metadata")
        clips[name]={"durationSeconds":duration,"sourceClipType":desc["animationType"]}
    return {"depotPath":row["sourceDepotPath"],"sourceSHA256":row["sha256"],
       "originalRig":ref,"clipCount":len(clips),"clips":clips,
       "runtimePlaybackVerified":False,"compressedKeysDecoded":False}
def run():
    source=json.loads(ORIGINAL.read_text("utf8"))["resources"]
    OUT.mkdir(parents=True,exist_ok=True)
    summaries={}
    for kind,rigkey,rootkey in (("mt28","mt28_rig","mt28_root"),
                                 ("supron","supron_rig","supron_root")):
        pose=rig(Path(source[rigkey]["json"]))
        lookup={b["name"]:b for b in pose}
        for name in BONES_REQUIRED[kind]:
            if name not in lookup:raise ValueError("Required source wheel joint missing: "+name)
        chains=[]
        for names in DOOR_NAMES[kind]:
            chain=[lookup[n] for n in names]
            if kind=="mt28":
                for a,b in zip(chain,chain[1:]):
                    if b["parentIndex"]!=a["index"]:
                        raise ValueError("Broken original MT28 5-joint door hierarchy")
            chains.append([b["index"] for b in chain])
        # Verify independent gameplay base rig against the deformation rig.
        # Both are original RED4 resources, not inferred from naming.
        base_ref=source[kind+"_base_rig"]
        base_pose=rig(Path(base_ref["json"]))
        base_lookup={b["name"]:b for b in base_pose}
        for wheel_name in BONES_REQUIRED[kind]:
            if wheel_name not in base_lookup:
                raise ValueError("Original base rig missing wheel "+wheel_name)
            if max(abs(base_lookup[wheel_name]["globalXYZ"][i]-
                       lookup[wheel_name]["globalXYZ"][i]) for i in (0,1))>0.001:
                raise ValueError("Base and deformation RED4 wheel rigs disagree")
        suspension_names=[b["name"] for b in base_pose
                          if b["name"].startswith("suspension_")]
        entity_keys=(
            ("mt28_root","mt28_body","mt28_doors","mt28_slots","mt28_wheel")
            if kind=="mt28" else
            ("supron_root","supron_body","supron_door_fl","supron_door_fr","supron_wheel"))
        entity_components=source_entities(source,entity_keys)
        wheel_mounts=[]
        for name in BONES_REQUIRED[kind]:
            b=lookup[name]
            # RED4 +Y longitudinal -> NorthStar +Z; X lateral unchanged.
            wheel_mounts.append({"name":name,"sourceXYZ":b["globalXYZ"],
                "northstarXZ":[b["globalXYZ"][0],b["globalXYZ"][1]],
                "runtimeVerticalAnchorVerified":False})
        rig_path=Path(source[rigkey]["json"])
        manifest={"schema":"northstar.vehicle.original-rig-pose.v1",
           "vehicle":kind,"originalSourceDepotPath":source[rigkey]["depotPath"],
           "originalRigSHA256":source[rigkey]["sha256"],
           "sourceJSONSHA256":sha(rig_path),
           "boneCount":len(pose),"bones":pose,
           "originalBaseRigDepotPath":base_ref["depotPath"],
           "originalBaseRigSHA256":base_ref["sha256"],
           "originalBaseRigBones":base_pose,
           "originalSuspensionJointNames":suspension_names,
           "sourceBaseAndDeformationWheelPosesMatch":True,
           "doorChainPaletteIndices":chains,"wheelMounts":wheel_mounts,
           "originalAnimationLibrary":source_animation_metadata(kind,source[rigkey]["depotPath"]),
           "sourceEntityComponents":entity_components,
           "coordinateMap":{"RED4_X":"NorthStar_X","RED4_Y":"NorthStar_Z",
             "RED4_Z":"NorthStar_Y"},
           "sourceVerticalPhysicalPivotVerified":False,
           "sourcePartSceneTransformsApplied":False,
           "sourceDoorAnimationsImported":False,
           "sourceSuspensionSpringDamperParametersVerified":False,
           "sourceEngineTorqueCurveVerified":False}
        path=PROJECT/"vehicles"/(f"mahir_{kind}.red4-rig.json" if kind=="mt28"
                                   else "mahir_supron.red4-rig.json")
        path.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+"\n","utf8")
        summaries[kind]={"sourceBones":len(pose),"doorChainCount":len(chains),
            "doorJointCount":sum(len(c) for c in chains),
            "sourceComponents":len(entity_components),"sourceRigSHA256":source[rigkey]["sha256"],
            "manifest":str(path),
            "wheelMounts":wheel_mounts}
    report={"schema":"northstar.vehicle.red4-source-rig-reconstruction.v1",
       "sourceArchive":str(source["mt28_rig"]["raw"]).split("vehicle_red4_original")[0],
       "sourceArchiveModified":False,"vehicles":summaries,
       "originalPhysicsNumbersNotDerivedFromRig":True,
       "originalDoorAnimationNotYetPlayable":True}
    (OUT/"report.json").write_text(json.dumps(report,indent=2)+"\n","utf8")
    print(json.dumps({k:{"bones":v["sourceBones"],
        "doorJoints":v["doorJointCount"],
        "sourceComponents":v["sourceComponents"],
        "wheelXZ":[w["northstarXZ"] for w in v["wheelMounts"]]}
        for k,v in summaries.items()},indent=2))
    return report
if __name__=="__main__":run()

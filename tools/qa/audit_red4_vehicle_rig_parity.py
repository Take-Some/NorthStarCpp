#!/usr/bin/env python3
"""Fail-closed original RED4 rig parity gate; source poses vs physical mounts.

Does not equate source metadata with animated GPU skinning or original handling.
"""
from __future__ import annotations
import hashlib,json,re,xml.etree.ElementTree as ET
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
BASE=ROOT.parent/"Projects/VehicleSystemsTest/assets"
EXPORT=ROOT/"out/qa/vehicle_red4_original/extraction_report.json"
OUT=ROOT/"out/qa/red4_vehicle_rig_parity.json"
SETS=(("mt28","lab_mt28",8,2),("supron","lab_car",4,4))
def inspect(name,rig,expected_wheels,expected_doors):
    file=BASE/"vehicles"/("mahir_"+name+".red4-rig.json")
    doc=json.loads(file.read_text("utf8"))
    refs=json.loads(EXPORT.read_text("utf8"))["resources"]
    source=refs[name+"_rig"]
    blockers=[]
    decoded=Path(source["json"]).read_bytes()
    raw=Path(source["raw"]).read_bytes()
    json_sha_changed=(doc["sourceJSONSHA256"]!=hashlib.sha256(decoded).hexdigest())
    if json_sha_changed:
        from tools.qa.restore_red4_vehicle_source_rigs import rig as decode_original
        if decode_original(Path(source["json"]))!=doc["bones"]:
            blockers.append("decoded_red4_rig_semantics_changed")
    if doc["originalRigSHA256"]!=hashlib.sha256(raw).hexdigest():
        blockers.append("raw_red4_rig_changed")
    base=refs[name+"_base_rig"]
    base_path=Path(base["raw"])
    if doc.get("originalBaseRigSHA256")!=hashlib.sha256(base_path.read_bytes()).hexdigest():
        blockers.append("original_gameplay_base_rig_hash_mismatch")
    source_suspension=doc.get("originalSuspensionJointNames",[])
    if len(source_suspension)!=expected_wheels:
        blockers.append("original_suspension_joint_count_mismatch")
    if not doc.get("sourceBaseAndDeformationWheelPosesMatch",False):
        blockers.append("original_base_and_deform_rigs_differ")
    if doc["boneCount"]!=len(doc["bones"]):
        blockers.append("source_bone_count_mismatch")
    palette={j["index"]:j for j in doc["bones"]}
    chains=doc["doorChainPaletteIndices"]
    if len(chains)!=expected_doors:blockers.append("door_chain_count_mismatch")
    joints=sum(len(x) for x in chains)
    if name=="mt28" and joints!=10:blockers.append("ten_joint_door_rig_not_preserved")
    for chain in chains:
        for index,jid in enumerate(chain):
            joint=palette[jid]
            parent=joint["parentIndex"]
            if index==0 and parent<0:blockers.append("door_root_unbound")
            if index and parent!=chain[index-1]:blockers.append("door_source_parent_chain_broken")
    authored=ET.parse(BASE/"vehicles"/(rig+".nvehicle")).getroot().findall("Wheel")
    if len(authored)!=expected_wheels or len(doc["wheelMounts"])!=expected_wheels:
        blockers.append("wheel_count_mismatch")
    wheel_deltas=[]
    for entry,mount in zip(authored,doc["wheelMounts"]):
        dist=max(abs(float(entry.get(axis))-mount["northstarXZ"][i])
                 for i,axis in enumerate(("x","z")))
        wheel_deltas.append(dist)
    if any(dist>0.001 for dist in wheel_deltas):
        blockers.append("wheel_mount_xz_not_source")
    if name=="supron":
        m=re.search(r'car:\s*\{[^}]*wheelbase:\s*([0-9.]+)',
            (BASE/"scripts/main.js").read_text("utf8"))
        if not m:blockers.append("missing_supron_script_wheelbase")
        else:
            sourcebase=abs(doc["wheelMounts"][0]["northstarXZ"][1]-
                           doc["wheelMounts"][2]["northstarXZ"][1])
            if abs(float(m.group(1))-sourcebase)>0.001:
                blockers.append("supron_script_wheelbase_mismatch")
    animations={}
    inventory=ROOT/"out/qa/vehicle_red4_original/animations_report.json"
    if inventory.is_file():
        records=json.loads(inventory.read_text("utf8"))["sources"]
        token="v_mahir_mt28_coach.anims" if name=="mt28" else "v_standard25_mahir_supron.anims"
        source_anims=[a for a in records if a["sourceDepotPath"].endswith(token)]
        if len(source_anims)==1:
            path=ROOT/"out/qa/vehicle_red4_original/raw"/Path(source_anims[0]["sourceDepotPath"])
            if hashlib.sha256(path.read_bytes()).hexdigest()!=source_anims[0]["sha256"]:
                blockers.append("source_animation_hash_mismatch")
            decoded=path.with_suffix(".anims.json")
            if decoded.is_file():
                tree=json.loads(decoded.read_text("utf8"))["Data"]["RootChunk"]
                if tree["rig"]["DepotPath"]["$value"]!=source["depotPath"]:
                    blockers.append("source_animation_uses_different_rig")
                for entry in tree["animations"]:
                    anim=entry["Data"]["animation"]["Data"]
                    animations[anim["name"]["$value"]]=float(anim["duration"])
            else:blockers.append("original_anims_not_decoded")
        else:blockers.append("original_anims_not_found")
    else:blockers.append("animation_provenance_report_missing")
    expected=("door_front_right",) if name=="mt28" else (
        "door_front_left","door_front_right","door_back_left","door_back_right")
    if any(k not in animations for k in expected):
        blockers.append("original_door_animation_clips_missing")
    return {"vehicle":name,"rigBoneCount":len(doc["bones"]),
      "sourceDoorJoints":joints,"sourceDoorChains":chains,
      "originalGameplayRigBones":len(doc.get("originalBaseRigBones",[])),
      "originalSuspensionJoints":len(source_suspension),
      "originalAnimationClipSeconds":animations,
      "originalComponentRecords":len(doc["sourceEntityComponents"]),
      "wheelMountErrorsMetres":wheel_deltas,
      "structureAndPhysicalXZSourceMatch":not blockers,
      "runtimeVisualTransformsOriginalVerified":False,
      "originalDoorAnimationPorted":False,
      "originalSpringDamperEngineTorqueVerified":False,
      "blockers":sorted(set(blockers))}
def run():
    rows={name:inspect(name,rig,wheels,doors) for name,rig,wheels,doors in SETS}
    return {"schema":"northstar.vehicle.red4-source-rig-parity.v1",
     "status":"PASS" if all(not d["blockers"] for d in rows.values()) else "BLOCKED",
     "vehicles":rows,
     "runtimeDoorSkinningAndOriginalHandlingVerified":False}
if __name__=="__main__":
    result=run()
    OUT.parent.mkdir(parents=True,exist_ok=True)
    OUT.write_text(json.dumps(result,indent=2)+"\n","utf8")
    print(json.dumps(result,indent=2))

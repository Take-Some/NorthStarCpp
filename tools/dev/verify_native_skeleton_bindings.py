#!/usr/bin/env python3
"""Ground original Naughty Dog joint IDs against NorthStar's native YMT.

Compares primary authored local binds (source PAK JOINT_HIERARCHY) against
the YMT used by Player. Helper bindings reconstructed by previous importer
are reported separately and NEVER treated as source-verified.
No source-game data is copied into sharedAssets.
"""
from __future__ import annotations
import argparse, hashlib, json, math, xml.etree.ElementTree as ET
from pathlib import Path
from tools.native_pak import NaughtyDogPak
from tools.dev.retarget_nightcity_npc_ycd import unpack

ROOT=Path(__file__).resolve().parents[2]
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
SOURCES={
    "ellie":ROOT.parent/"Shared/Source/NorthStarCpp/characters/ellie/actor97/ellie-skel.pak",
    "isaac":Path(r"C:\Users\Kayla\Documents\NorthStar\Extracted\TLOU2\archives\sp-common\actor97\isaac-skel.pak"),
}

def inspect(slug:str,source:Path)->dict:
    pak=NaughtyDogPak(source)
    original=pak.skeleton()
    target=SHARED/"characters"/slug/"models"/(slug+".ymt")
    parsed=ET.fromstring(unpack(target))
    bones=parsed.findall("./Skeleton/Joint")
    names=original["names"]
    parents=original["parents"]
    errors=[]
    if len(bones)!=len(names):
        errors.append(f"joint_count {len(bones)} != {len(names)}")
    maximum=0.
    root_indices=[]
    for i in range(min(len(bones),len(names))):
        node=bones[i]
        if node.get("name")!=names[i]:
            errors.append(f"joint {i} name mismatch")
        if int(node.get("parent_index"))!=parents[i]:
            errors.append(f"joint {i} parent mismatch")
        xforms=original["bind"][i]
        observed=tuple(float(node.get(k)) for k in (
            "tx","ty","tz","qx","qy","qz","qw","sx","sy","sz"))
        expected=(*xforms[0],*xforms[1],*xforms[2])
        delta=max(abs(a-b) for a,b in zip(observed,expected))
        maximum=max(maximum,delta)
        if delta>3e-6:errors.append(f"joint {i} bind mismatch {delta:g}")
        p=i
        while parents[p]>=0:p=parents[p]
        if p==0:root_indices.append(i)
    count_main=original["authored_transform_count"]
    if len(root_indices)!=count_main:
        errors.append("primary transform count mismatch")
    return {
        "actor":slug,
        "source_pak":str(source),"source_pak_sha256":original["source_sha256"],
        "source_joint_count":original["joint_count"],
        "ymt_joint_count":len(bones),
        "source_primary_authored_count":count_main,
        "primary_original_joint_ids":root_indices,
        "derived_helper_bindings":original["reconstructed_helper_transforms"],
        "primary_pose_max_component_difference":maximum,
        "name_and_parent_matches":not any("name" in e or "parent" in e for e in errors),
        "primary_binds_match":not errors,
        "helper_binds_original_verified":False,
        "errors":errors[:50],
    }

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--output",type=Path,default=ROOT/"out/tlou2_native/skeleton_binding_qa.json")
    args=p.parse_args()
    results=[inspect(slug,source) for slug,source in SOURCES.items()]
    report={
        "schema":"northstar.tlou2.native_joint_hierarchy_bindings.v1",
        "original_primary_rigs_verified":all(x["primary_binds_match"] for x in results),
        "full_helper_skeleton_verified":False,
        "ice_track_to_joint_mapping_verified":False,
        "actors":results
    }
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
    for x in results:
        print(x["actor"],"JOINTS",x["source_joint_count"],
              "PRIMARY",x["source_primary_authored_count"],
              "HELPERS",x["derived_helper_bindings"],
              "MAX_ERROR",x["primary_pose_max_component_difference"],
              "MISMATCHES",x["errors"][:5])
    if not report["original_primary_rigs_verified"]:
        raise SystemExit(2)
if __name__=="__main__":main()

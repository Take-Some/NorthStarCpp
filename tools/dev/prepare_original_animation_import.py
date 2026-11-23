#!/usr/bin/env python3
"""Source-verified TLOU2 ICE -> original YCD import queue.

Never synthesizes poses or relabels compressed ICE as playable YCD. Conversion
is permitted ONLY from an externally verified, SHA256-bound full TRS manifest.
Game bytes remain private and are never copied into git-tracked assets.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/"tools"))
from native_ice_header import parse_header
from native_decoded_tracks_to_ycd import build,unpack_nef8
from native_pak import NaughtyDogPak

STAGING=ROOT/"out/tlou2_native"
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
EXACT_ELLIE={
 "idle":"ellie-mm-explore-idle",
 "walk":"ellie-mm-explore-walk-loop-fw",
 "run":"ellie-mm-explore-run-loop-fw",
 "sprint":"ellie-mm-explore-sprint-loop-fw",
}
# Do not assign cinematic roles to Isaac based merely on the word "isaac"
# in the PAK's scene name. Actor references MUST be explicitly "isaac=".
PLAYABLE={"idle","walk","run","sprint","jump","fall"}

def sha(blob:bytes)->str:
    return hashlib.sha256(blob).hexdigest()

def source_rows(slug):
    folder=STAGING/("ice_animations" if slug=="ellie" else "ice_isaac")
    manifest=json.loads((folder/"manifest.json").read_text(encoding="utf8"))
    return folder,manifest["clips"]

def prepare():
    ellie_folder,ellie=source_rows("ellie")
    _,isaac=source_rows("isaac")
    by_name={}
    for entry in ellie:
        by_name.setdefault(entry["name"],[]).append(entry)
    original={}
    for role,name in EXACT_ELLIE.items():
        matches=by_name.get(name,[])
        if len(matches)!=1:
            raise ValueError(f"Original Ellie clip {name}: {len(matches)} sources")
        entry=matches[0]
        source=ellie_folder/entry["filename"]
        raw=source.read_bytes()
        if len(raw)!=entry["bytes"] or sha(raw)!=entry["sha256"]:
            raise ValueError("Source bytes changed: "+name)
        ice=parse_header(raw)
        if ice["kind"]!="compressed_ice_clip":
            raise ValueError("Not a self-contained ICE source: "+name)
        original[role]={
            "clip":name,"source_file":str(source.resolve()),
            "source_sha256":sha(raw),"frames":ice["frame_count"],
            "fps":ice["sample_rate_hz"],"ice_codec_version":ice["codec_version"],
            "bytes":len(raw),"original_pack":entry["source_pack_name"],
            "decode_status":"compressed_ICE_not_decoded",
            "ycd_status":"not_created",
        }
    # Scan actor references rather than guessing the actor from filename.
    isaac_refs=[]
    banks={str(Path(x["source_pak"]).resolve()) for x in isaac}
    banks.update(str(p.resolve()) for p in
                 (STAGING/"extracted").rglob("*isaac*.pak"))
    for bank in sorted(banks):
        try:
            pak=NaughtyDogPak(Path(bank))
        except (OSError,ValueError,IndexError) as exc:
            # CIN metadata headers need not be ANIM-bearing PAK archives.
            continue
        for record in pak.typed("ANIM"):
            name=record["name"]
            if name.startswith("isaac="):
                isaac_refs.append({"source_pak":bank,"actor_ref":name})
    return {
        "schema":"northstar.tlou2.original-animation-import-queue.v1",
        "source_provenance":"original game PAK / ICE SHA256 checked",
        "ellie_original_ice_total":len(ellie),
        "isaac_original_ice_total":len(isaac),
        "ellie_requested_originals":original,
        "isaac_explicit_actor_refs":isaac_refs,
        "isaac_locomotion_clip_mapping":"unverified",
        "decoder":"not_available",
        "decoded_original_joint_frames":0,
        "installed_original_ycd":0,
        "note":"No procedural, Abby-derived, or renamed ICE motions are represented as original YCD.",
    }

def install_verified(args,report):
    # Safe, fail-closed private conversion stage. No character manifest change
    # until each clip has separately verified full native bone tracks.
    source_dir=args.decoded
    if not source_dir.is_dir():
        raise ValueError("No decoded native tracks directory: "+str(source_dir))
    documents=list(source_dir.glob("*.json"))
    if not documents:
        raise ValueError("No decoded original ICE/STM TRS manifests: "+str(source_dir))
    required=set(args.require)
    produced={}
    for file in documents:
        doc=json.loads(file.read_text(encoding="utf8"))
        actor=doc.get("character")
        if actor not in ("ellie","isaac"):
            raise ValueError("Unknown decoded original actor "+str(actor))
        expected_prefix=f"characters/{actor}/animations/"
        logical=doc.get("logical_path")
        if not isinstance(logical,str) or not logical.startswith(expected_prefix):
            raise ValueError("Decoded YCD not in character catalog: "+str(file))
        name=logical.removeprefix(expected_prefix).removesuffix(".ycd")
        if name not in required:
            continue
        if doc.get("skeleton_reference")!=f"characters/{actor}/models/{actor}.ymt":
            raise ValueError("Non-native original skeleton binding")
        if actor=="ellie":
            expected=report["ellie_requested_originals"].get(name)
            if expected is None:
                raise ValueError("No exact original ICE source established for "+name)
            if (Path(doc["source_file"]).resolve()!=Path(expected["source_file"]).resolve()
                or doc.get("source_sha256")!=expected["source_sha256"]):
                raise ValueError("Original ICE source mismatch for Ellie "+name)
        else:
            # The extracted "finding-isaac" bank contains many OTHER actors.
            # Do not accept any male/NPC track until actor-specific bind is proven.
            raise ValueError("Isaac actor-specific original stream mapping unverified")
        generated,info=build(doc)
        produced[(actor,name)]=(generated,info)
    expected={(actor,name) for actor in ("ellie","isaac") for name in required}
    missing=expected-set(produced)
    if missing:
        raise ValueError("Refusing partial original install; missing original decoded "+
                         "YCD roles: "+", ".join(f"{a}/{n}" for a,n in sorted(missing)))
    if not args.apply:
        print("VERIFIED",len(produced),"original YCD in memory; add --apply to install")
        return
    for (actor,name),(blob,info) in produced.items():
        filename=SHARED/"characters"/actor/"animations"/(name+".ycd")
        if filename.exists():
            backup=STAGING/"authored_backup_before_original"/actor/(name+".ycd")
            backup.parent.mkdir(parents=True,exist_ok=True)
            if backup.exists() and backup.read_bytes()!=filename.read_bytes():
                raise ValueError("Original backup collision")
            if not backup.exists():backup.write_bytes(filename.read_bytes())
        filename.write_bytes(blob)
        print("INSTALLED ORIGINAL",actor,name,info["frames"],"frames")
    # Individual catalog roles already point to these same YCD paths.
    # Do not alter the catalog or publicly commit game-derived files.

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output",type=Path,
        default=STAGING/"exact_original_animation_queue.json")
    parser.add_argument("--decoded",type=Path,
        default=Path(r"C:\Users\Kayla\Documents\NorthStar\Extracted\TLOU2\decoded"))
    parser.add_argument("--require",nargs="+",default=sorted(PLAYABLE))
    parser.add_argument("--install-verified",action="store_true")
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    report=prepare()
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(report,indent=2,ensure_ascii=False)+"\n",
                           encoding="utf8")
    print("SOURCE VERIFICATION PASS: Ellie",report["ellie_original_ice_total"],
          "Isaac scene",report["isaac_original_ice_total"],
          "explicit Isaac actor refs",len(report["isaac_explicit_actor_refs"]))
    for role,clip in report["ellie_requested_originals"].items():
        print("ORIGINAL",role,clip["clip"],"frames",clip["frames"],
              "codec",clip["ice_codec_version"],"status=COMPRESSED")
    if args.install_verified:
        install_verified(args,report)

if __name__=="__main__":
    try:main()
    except Exception as exc:
        print("ORIGINAL IMPORT FAILED:",str(exc),file=sys.stderr)
        raise SystemExit(2)

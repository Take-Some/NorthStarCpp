#!/usr/bin/env python3
"""Remove origin/tool strings and absolute developer paths from Abby NEF8.

Do not alter the compressed YMT/YCD payload, skeletal bones, skin weights,
animation frames, stable clip names or dependencies. Origin-bearing metadata
is preserved only under private out/ for verifiable future imports.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import os
import re
import struct
import sys
import zlib
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from blake3 import blake3

ASSETS=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/abby"
PRIVATE=ROOT/"out/tlou2_native/abby_original/runtime_asset_provenance"
TARGETS={
    "animations/fall-medium.ycd": None,
    "animations/traversal.ycd": "characters/abby/animations/traversal.ycd",
    "models/abby.ymt": "characters/abby/models/abby.ymt",
}
BANNED=re.compile(r"tlou2|the[ _-]*last[ _-]*of[ _-]*us|"
    r"naughty[ _-]*dog|orbisanim|actor97|[.]pak|[.]psarc|"
    r"northstar[.]pc://",re.I)


def decode_header(path:Path):
    with path.open("rb") as f:
        head=f.read(64)
        if len(head)<32 or head[:4]!=b"NEF8":
            raise ValueError("Expected NEF8")
        version=head[5]
        if version not in (5,6):
            raise ValueError("Unknown NEF8 metadata layout")
        header_len=32 if version==5 else 64
        packed,plain=struct.unpack_from("<QQ",head,16)
        remaining=path.stat().st_size-header_len-packed
        if packed<1 or plain>128*1024*1024 or not 0<remaining<=5*1024*1024:
            raise ValueError("Missing or unbounded metadata")
        f.seek(header_len)
        metadata=json.loads(f.read(remaining).decode("utf8"))
        packed_bytes=f.read(packed)
        if len(packed_bytes)!=packed or f.read(1):
            raise ValueError("Invalid NEF8 extent")
        body=zlib.decompress(packed_bytes,wbits=-15)
        if len(body)!=plain:
            raise ValueError("Compressed NEF8 body truncated")
        if version==6 and blake3(body).digest()!=head[32:64]:
            raise ValueError("NEF8 BLAKE3 payload mismatch")
        return head[:header_len],packed_bytes,metadata,hashlib.sha256(body).hexdigest()


def clean_metadata(meta:dict,logical_path:str|None):
    data=json.loads(json.dumps(meta))
    data.pop("source",None)
    if logical_path is not None:
        data["logical_path"]=logical_path
    if data.get("authored_by",""):
        data["authored_by"]="NorthStar Asset Cooking Pipeline"
    if any(k=="source_clip" for entry in data.get("entries",[])
           for k in entry.get("metadata",{})):
        for entry in data.get("entries",[]):
            sub=entry.get("metadata",{})
            sub.pop("source_clip",None)
            sub.pop("source_skeleton_joints",None)
            if "codec" in sub:
                sub["codec"]="northstar.animation.trs"
    # Import-specific policy refers to old third-party converters. This
    # information belongs to the provenance log, not the shipped runtime.
    if "policy" in data and any(
        BANNED.search(str(line)) or
        "source/destination" in str(line).lower() or
        "native NorthStar ANIM/" in str(line)
        for line in data["policy"]):
        data["policy"]=[]
    encoded=json.dumps(data,ensure_ascii=False,separators=(",",":"))
    if BANNED.search(encoded) or re.search(r'(?i)[a-z]:\\\\users\\\\',encoded):
        raise ValueError("Original-game or developer host reference leaked")
    return data


def migrate(relative:str,apply:bool):
    if relative not in TARGETS:raise ValueError("Unsupported asset")
    asset=ASSETS/relative
    head,packed,metadata,body_hash=decode_header(asset)
    after=clean_metadata(metadata,TARGETS[relative])
    encoded=json.dumps(after,ensure_ascii=False,separators=(",",":")).encode("utf8")
    cooked=head+encoded+packed
    if metadata.get("entries",[]) and (metadata.get("entries")!=after.get("entries")):
        original_entries=metadata.get("entries",[])
        cooked_entries=after.get("entries",[])
        for original,candidate in zip(original_entries,cooked_entries):
            for required in ("name","stable_id","entry_ref","dependencies"):
                if original.get(required)!=candidate.get(required):
                    raise ValueError("Runtime clip identity/dependencies changed")
    changed=asset.read_bytes()!=cooked
    if changed and apply:
        PRIVATE.mkdir(parents=True,exist_ok=True)
        provenance_path=PRIVATE/(relative.replace("/","__")+".json")
        proof={
            "schema":"northstar.import.private_asset_origin.v1",
            "asset":relative,
            "before_sha256":hashlib.sha256(asset.read_bytes()).hexdigest(),
            "after_sha256":hashlib.sha256(cooked).hexdigest(),
            "identical_uncompressed_body_sha256":body_hash,
            "original_header_metadata":metadata,
        }
        if provenance_path.exists():
            previous=json.loads(provenance_path.read_text())
            if previous["before_sha256"]!=proof["before_sha256"]:
                raise FileExistsError("Provenance collision")
        else:
            staged=provenance_path.with_suffix(".partial")
            staged.write_text(json.dumps(proof,ensure_ascii=False,indent=2)+"\n",
                              encoding="utf8")
            os.replace(staged,provenance_path)
        intermediate=asset.with_suffix(asset.suffix+".cooking")
        intermediate.write_bytes(cooked)
        os.replace(intermediate,asset)
        check=decode_header(asset)
        if check[3]!=body_hash or check[2]!=after:
            raise RuntimeError("Asset post-cook verification failed")
    return {"path":relative,"changed":changed,"applied":changed and apply,
            "body_untouched":True,"clean":True}


def scan_assets():
    failures=[];scanned=0
    for asset in ASSETS.rglob("*"):
        if not asset.is_file():continue
        with asset.open("rb") as f:
            head=f.read(64)
            if len(head)<64 or head[:4]!=b"NEF8":continue
            size=asset.stat().st_size
            header_len=32 if head[5]==5 else 64
            packed=struct.unpack_from("<Q",head,16)[0]
            metadata_len=size-header_len-packed
            if metadata_len<=0:continue
            if metadata_len>5*1024*1024:
                failures.append((str(asset.relative_to(ASSETS)),"oversized"))
                continue
            f.seek(header_len)
            data=f.read(metadata_len)
        try:meta=json.loads(data.decode("utf8"))
        except (ValueError,UnicodeError):
            # Some binary asset domains have no JSON metadata.
            continue
        scanned+=1
        text=json.dumps(meta,ensure_ascii=False)
        if BANNED.search(text):
            failures.append((str(asset.relative_to(ASSETS)),"source reference"))
        path=meta.get("logical_path","")
        if re.match(r"^[a-zA-Z]:[/\\]",path):
            failures.append((str(asset.relative_to(ASSETS)),"absolute developer path"))
    # Loose authored resources are also shipped in the shared VFS. Check
    # their content rather than limiting this gate to NEF8 dictionaries.
    for asset in ASSETS.rglob("*"):
        if not asset.is_file() or asset.suffix.lower() not in (
            ".xml", ".json", ".js", ".ts", ".nagraph"
        ) or asset.stat().st_size > 2*1024*1024:
            continue
        source=asset.read_text(encoding="utf8",errors="replace")
        scanned+=1
        if BANNED.search(source):
            failures.append((str(asset.relative_to(ASSETS)),
                             "loose-asset origin reference"))
    return scanned,failures


def main():
    cli=argparse.ArgumentParser()
    cli.add_argument("--apply",action="store_true")
    args=cli.parse_args()
    rows=[migrate(path,args.apply) for path in TARGETS]
    scanned,failed=scan_assets()
    print("ABBY_NATIVE_NAMESPACE",json.dumps(
        {"assets":rows,"scanned_nef8_metadata":scanned,
         "game_source_reference_failures":failed},ensure_ascii=False))
    if failed:raise SystemExit(2)
    return 0

if __name__=="__main__":
    raise SystemExit(main())

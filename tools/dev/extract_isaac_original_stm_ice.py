#!/usr/bin/env python3
"""Parse original TLOU2 ANIMMAGICSTR page records and extract actor-bound ICE.

Unlike a magic-signature scan, each page is validated through its native
resource directory. An 'ANIM' record supplies original actor name, actor hash
and page-local pointer to an ICE clip. Only records named 'isaac=...' may be
exported to the Isaac staging area. No skeletal ICE decompression is claimed.
No changes to Player or sharedAssets are made.
"""
from __future__ import annotations

import argparse
from collections import Counter,defaultdict
import hashlib
import json
from pathlib import Path
import re
import struct
import os

from tools.native_ice_header import parse_header,IceFormatError
from tools.native_pak import NaughtyDogPak

ROOT=Path(__file__).resolve().parents[2]
STREAMS=Path(r"C:\Users\Kayla\Documents\NorthStar\Extracted\TLOU2\animations\isaac\cinematic_streams")
DEST=ROOT/"out/tlou2_native/isaac_original_ice"
ISAAC_SKEL=Path(r"C:\Users\Kayla\Documents\NorthStar\Extracted\TLOU2\archives\sp-common\actor97\isaac-skel.pak")
MARKER=bytes.fromhex("efbeaddeefbeadde")

class CinematicPageError(ValueError):
    pass

def _read_at(data:bytes, offset:int, fmt:str):
    if offset<0 or offset+struct.calcsize(fmt)>len(data):
        raise CinematicPageError("Offset outside original STM")
    return struct.unpack_from(fmt,data,offset)

def _name(data:bytes,page:int,rel:int,limit:int)->str:
    pos=page+rel
    if pos<page or pos>=limit:
        raise CinematicPageError("Invalid page-relative resource string")
    end=data.find(b"\0",pos,limit)
    if end<0 or end-pos>512:
        raise CinematicPageError("Unterminated or oversized original resource name")
    return data[pos:end].decode("utf8")

def read_stm_pages(path:Path)->list[dict]:
    data=path.read_bytes()
    if len(data)<192 or data[4:16]!=b"ANIMMAGICSTR":
        raise CinematicPageError("Invalid original cinematic STM magic")
    if _read_at(data,16,"<I")[0]!=2681 or _read_at(data,32,"<I")[0]!=1:
        raise CinematicPageError("Unexpected original STM version/page structure")
    marker=0xc0
    pages=[]
    while marker<len(data):
        if data[marker:marker+8]!=MARKER:
            raise CinematicPageError(f"Missing original page marker {marker:#x}")
        length=_read_at(data,marker+12,"<I")[0]
        nitems=_read_at(data,marker+18,"<H")[0]
        if not 128<=length<=20*1024*1024 or nitems!=3:
            raise CinematicPageError("Unexpected STM source page extent/resources")
        nextpage=marker+0xc0+length
        # The final page has no 0xc0 spacer before EOF.
        if nextpage>len(data) and marker+length==len(data):
            nextpage=len(data)
        if nextpage>len(data):
            raise CinematicPageError("Source page exceeds stream")
        if nextpage<len(data) and data[nextpage:nextpage+8]!=MARKER:
            raise CinematicPageError("Discontinuous original STM pages")
        first=marker+20
        itemrel=_read_at(data,first+8,"<I")[0]
        item=marker+itemrel
        if not marker<=item<=nextpage-0x68:
            raise CinematicPageError("ANIM directory entry outside page")
        name_rel,type_rel=_read_at(data,item,"<QQ")
        name=_name(data,marker,name_rel,nextpage)
        kind=_name(data,marker,type_rel,nextpage)
        if kind!="ANIM" or "=" not in name:
            raise CinematicPageError("STM page lacks actor-qualified ANIM record")
        actor=name.split("=",1)[0]
        actorhash=_read_at(data,item+0x50,"<I")[0]
        cliprel=_read_at(data,item+0x38,"<Q")[0]
        clipstart=marker+cliprel
        if not marker+0x50<=clipstart<item-64:
            raise CinematicPageError("ANIM->ICE points outside its source page")
        size=_read_at(data,clipstart+8,"<I")[0]
        if not 64<=size<=20*1024*1024 or clipstart+size>item:
            raise CinematicPageError("Original ICE region overlaps STM ANIM record")
        blob=data[clipstart:clipstart+size]
        header=parse_header(blob)
        if header["kind"]!="compressed_ice_clip":
            raise CinematicPageError("STM ANIM references external/undecodable source")
        pages.append({
            "source_stm":str(path.resolve()),
            "original_source_sha256":None,
            "page_offset":marker,
            "page_extent":nextpage-marker,
            "anim_resource_offset":item,
            "original_anim_name":name,
            "actor":actor,
            "actor_hash":f"{actorhash:08x}",
            "ice_offset":clipstart,
            "ice_bytes":size,
            "ice_sha256":hashlib.sha256(blob).hexdigest(),
            "ice_codec_version":header["codec_version"],
            "frame_count":header["frame_count"],
            "sample_rate_hz":header["sample_rate_hz"],
            "playable_skeletal_ycd":False,
            "ice_skeletal_keys_decoded":False,
        })
        marker=nextpage
    if marker!=len(data) or not pages:
        raise CinematicPageError("Unconsumed STM content")
    digest=hashlib.sha256(data).hexdigest()
    for page in pages:page["original_source_sha256"]=digest
    return pages

def extract(stream_root:Path=STREAMS,destination:Path=DEST,apply:bool=False)->dict:
    destination=destination.resolve()
    runtime=(ROOT/"engine/northstarcpp/resources/sharedAssets").resolve()
    if destination.is_relative_to(runtime):
        raise CinematicPageError("Cannot install compressed ICE as playable YCD")
    rig=NaughtyDogPak(ISAAC_SKEL)
    hierarchy=rig.typed("JOINT_HIERARCHY")
    if len(hierarchy)!=1:
        raise CinematicPageError("Expected original Isaac JOINT_HIERARCHY")
    native_actor_hash=rig.u32(hierarchy[0]["offset"]+0x34)
    if native_actor_hash==0:
        raise CinematicPageError("Invalid skeleton actor ID")
    rig_joints=rig.skeleton()["joint_count"]
    rows=[]
    names_seen=set()
    all_actors=Counter()
    for path in sorted(stream_root.rglob("*.stm")):
        pages=read_stm_pages(path)
        segment=re.search(r"refusal=(\d+)",path.name)
        if segment is None:
            raise CinematicPageError("Unknown original scene segment name")
        seg=segment.group(1)
        actor_indices=defaultdict(int)
        for page in pages:
            actor=page["actor"]
            all_actors[actor]+=1
            actor_indices[actor]+=1
            if actor!="isaac":continue
            page=dict(page)
            page["scene_segment"]=seg
            if int(page["actor_hash"],16)!=native_actor_hash:
                raise CinematicPageError("Actor hash mismatch with original Isaac skeleton")
            page["actor_chunk_ordinal"]=actor_indices[actor]
            page["actor_role_verified_by_native_anim_name"]=True
            pathdest=destination/("segment_"+seg)/(f"isaac_chunk_{actor_indices[actor]:04d}.iceanim")
            page["output_ice"]=str(pathdest)
            if str(pathdest) in names_seen:
                raise CinematicPageError("Duplicate original source destination")
            names_seen.add(str(pathdest))
            if apply:
                original=path.read_bytes()
                raw=original[page["ice_offset"]:page["ice_offset"]+page["ice_bytes"]]
                if hashlib.sha256(raw).hexdigest()!=page["ice_sha256"]:
                    raise CinematicPageError("Original ICE hash mismatch before extraction")
                pathdest.parent.mkdir(parents=True,exist_ok=True)
                if pathdest.exists() and pathdest.read_bytes()!=raw:
                    raise FileExistsError("Existing ICE does not match original source")
                if not pathdest.exists():
                    partial=pathdest.with_suffix(".partial")
                    partial.write_bytes(raw)
                    os.replace(partial,pathdest)
            rows.append(page)
        print("STM",seg,"SOURCE_PAGES",len(pages),
              "ISAAC_PAGES",actor_indices["isaac"],flush=True)
    report={
        "schema":"northstar.tlou2.isaac_actor_original_stream_ice.v1",
        "source_streams":len({r["source_stm"] for r in rows}),
        "original_isaac_ice_clips":len(rows),
        "original_isaac_total_compressed_bytes":sum(r["ice_bytes"] for r in rows),
        "actor_hashes":sorted(set(r["actor_hash"] for r in rows)),
        "source_skeleton_pak":str(ISAAC_SKEL),
        "source_skeleton_pak_sha256":hashlib.sha256(rig.data).hexdigest(),
        "source_skeleton_joint_count":rig_joints,
        "actor_hash_matches_source_joint_hierarchy":True,
        "actors_in_multiactor_stream":dict(sorted(all_actors.items())),
        "source_actor_binding_verified":True,
        "ice_skeletal_tracks_decoded":False,
        "playable_skeletal_ycd":False,
        "extracted":apply,
        "clips":rows
    }
    if apply:
        destination.mkdir(parents=True,exist_ok=True)
        (destination/"manifest.json").write_text(
            json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    return report

def main():
    a=argparse.ArgumentParser()
    a.add_argument("--extract",action="store_true")
    a.add_argument("--out",type=Path,default=DEST)
    args=a.parse_args()
    report=extract(destination=args.out,apply=args.extract)
    print("ISAAC ORIGINAL ICE",report["original_isaac_ice_clips"],
          "COMPRESSED_BYTES",report["original_isaac_total_compressed_bytes"],
          "SOURCE_ACTOR_HASH",report["actor_hashes"],"EXTRACTED",args.extract)
if __name__=="__main__":main()

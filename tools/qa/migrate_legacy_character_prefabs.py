#!/usr/bin/env python3
"""Migrate active NorthStar projects from obsolete Abby visuals to female_urban_01.

Handles UTF-8 JavaScript configs and NEF8 v2 / NSCK binary scene records.
Preserves all scene entity IDs, untouched record payloads and streaming metadata.
Original scenes are backed up outside the Projects tree. Repeated runs are safe.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys
import zlib

from blake3 import blake3

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.dev.scene_binary import read_nef8_scene_records
from tools.dev.scene_nef8_chunked import MAX_SIZE
PROJECTS=ROOT.parent/"Projects"
BACKUPS=ROOT/"out/qa/female_urban_prefab_migration_backups"
REPORT=ROOT/"out/qa/female_urban_prefab_migration.json"

OLD_PREFAB=b"prefabs/characters/abby.nprefab"
NEW_PREFAB=b"prefabs/characters/female_urban_01.nprefab"
OLD_MODEL=b"characters/abby/models/abby.ydd"
NEW_MODEL=b"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd"

CONFIG_REWRITES={
    b'prefabs/characters/abby.nprefab': NEW_PREFAB,
    b'bone: "r_hand_prop_attachment"': b'bone: "WeaponRight"',
    b"active Abby skeletal pose": b"active humanoid skeleton pose",
    b"Abby Pistol Demo |": b"Female Urban Pistol Demo |",
}
LAB_REWRITES={
    b'{id:"abby",label:"Abby",': b'{id:"female_urban_01",label:"Female Urban",',
    b'#selected="abby";': b'#selected="female_urban_01";',
    b'??"abby";': b'??"female_urban_01";',
    b'1 ABBY  2 ELLIE': b'1 FEMALE URBAN  2 ELLIE',
    b'1 Abby, 2 Ellie': b'1 Female Urban, 2 Ellie',
}

def backup(path:Path):
    destination=BACKUPS/path.relative_to(ROOT)
    destination.parent.mkdir(parents=True,exist_ok=True)
    content=path.read_bytes()
    if destination.exists():
        if destination.read_bytes()!=content:
            # A backup from an earlier run must never be overwritten.
            return
    else:
        destination.write_bytes(content)


def replace_binary_references(kind:int, payload:bytes)->bytes:
    if kind==2 and OLD_MODEL in payload:
        old=struct.pack("<H",len(OLD_MODEL))+OLD_MODEL
        if payload.count(old)!=1:
            raise ValueError("Unexpected entity asset reference encoding")
        return payload.replace(old,struct.pack("<H",len(NEW_MODEL))+NEW_MODEL)
    if kind==7 and OLD_PREFAB in payload:
        length=struct.unpack_from("<H",payload)[0]
        name=payload[2:2+length]
        if name!=b"northstar.gameplay.skeletal_mesh":
            raise ValueError("Unsupported scene prefab reference component")
        offset=2+length+4
        current=struct.unpack_from("<I",payload,offset)[0]
        value=payload[offset+4:]
        if current!=len(value) or value.count(OLD_PREFAB)!=1:
            raise ValueError("Invalid native prefab component payload")
        rewritten=value.replace(OLD_PREFAB,NEW_PREFAB)
        return payload[:offset]+struct.pack("<I",len(rewritten))+rewritten
    return payload


def reencode_scene(source:bytes)->tuple[bytes,int]:
    if (source[:4]!=b"NEF8" or len(source)<204 or
        struct.unpack_from("<6H",source,4)!=(1,128,6,2,2,0)):
        raise ValueError("Unsupported or invalid NEF8 Scene codec")
    start,compressed,plain_len,record_count,meta_start,meta_len=struct.unpack_from("<6Q",source,16)
    if not(128+16+60==start==meta_start+meta_len and compressed==len(source)-start):
        raise ValueError("Only canonical one-chunk NSCK scene is supported")
    table=bytearray(source[128:start])
    if table[:4]!=b"NSCK" or struct.unpack_from("<II",table,8)!=(1,60):
        raise ValueError("Expected one scene chunk")
    kind,reserved,name_len,chunk_count,offset,zipped,expanded,digest,crc=struct.unpack_from("<BBHIQII32sI",table,16)
    if kind!=0 or reserved or name_len or chunk_count!=record_count or offset!=start:
        raise ValueError("Unexpected source streaming chunk layout")
    original=zlib.decompress(source[start:],-15)
    if len(original)!=expanded or len(original)!=plain_len or blake3(original).digest()!=digest:
        raise ValueError("Corrupt original scene payload")
    if original[:4]!=b"NSLR" or struct.unpack_from("<HHII",original,4)!=(2,0,record_count,28):
        raise ValueError("Unexpected scene record directory")
    cursor=16+record_count*28
    records=[]
    count=0
    for i in range(record_count):
        k,version,eid,begin,size,checksum,ordinal=struct.unpack_from("<HHQIIII",original,16+28*i)
        if begin!=cursor or size>len(original)-cursor:
            raise ValueError("Invalid scene record offset")
        content=original[cursor:cursor+size]
        if zlib.crc32(content)!=checksum:
            raise ValueError("Invalid scene record CRC")
        replacement=replace_binary_references(k,content)
        count+=int(replacement!=content)
        records.append((k,version,eid,ordinal,replacement))
        cursor+=size
    if cursor!=len(original):
        raise ValueError("Trailing scene record bytes")
    if not count:
        return source,0
    body=bytearray(original[:16])
    body.extend(bytes(record_count*28))
    cursor=16+record_count*28
    for i,(k,version,eid,ordinal,content) in enumerate(records):
        struct.pack_into("<HHQIIII",body,16+28*i,k,version,eid,cursor,
                         len(content),zlib.crc32(content),ordinal)
        body.extend(content)
        cursor+=len(content)
    if len(body)>MAX_SIZE:
        raise ValueError("Scene exceeds maximum size after migration")
    deflate=zlib.compressobj(9,wbits=-15)
    chunk=deflate.compress(bytes(body))+deflate.flush()
    struct.pack_into("<BBHIQII32sI",table,16,0,0,0,record_count,
                     start,len(chunk),len(body),blake3(body).digest(),zlib.crc32(chunk))
    header=bytearray(source[:128])
    struct.pack_into("<6Q",header,16,start,len(chunk),len(body),record_count,128,len(table))
    header[64:96]=blake3(body).digest()
    header[96:112]=blake3(table).digest()[:16]
    result=bytes(header)+bytes(table)+chunk
    actual=read_nef8_scene_records(result)
    if len(actual)!=record_count:
        raise ValueError("Scene verification: record count changed")
    for (k,version,eid,ordinal,payload),(verified_kind,verified_eid,verified_payload) in zip(records,actual):
        if verified_kind!=k or verified_eid!=eid or verified_payload!=payload:
            raise ValueError("Scene roundtrip lost entity/payload")
    if OLD_MODEL in b"".join(payload for _,_,_,_,payload in records) or OLD_PREFAB in b"".join(payload for _,_,_,_,payload in records):
        raise ValueError("Scene still contains obsolete prefab references")
    return result,count


def plan():
    result={}
    for name in ["AbbyPistolDemo","TerrainExplorerDemo"]:
        p=PROJECTS/name/"assets/scripts/playerConfig.js"
        data=p.read_bytes()
        modified=data
        for a,b in CONFIG_REWRITES.items():
            modified=modified.replace(a,b)
        if modified!=data:result[p]=(modified,"player_config")
    lab=PROJECTS/"CharacterSwitchLab"
    p=lab/"assets/scripts/playerConfig.js"
    if p.exists():
        original=p.read_bytes()
        changed=original.replace(OLD_PREFAB,NEW_PREFAB).replace(
            b"1 Abby | 2 Ellie",b"1 Female Urban | 2 Ellie")
        if changed!=original:result[p]=(changed,"player_config")
    p=lab/"assets/scripts/main.js"
    if p.exists():
        original=p.read_bytes()
        changed=original
        for old,new in LAB_REWRITES.items():
            changed=changed.replace(old,new)
        if changed!=original:result[p]=(changed,"switch_lab")
    for scene in sorted(PROJECTS.glob("*/*.nscn")):
        data=scene.read_bytes()
        try:
            records=read_nef8_scene_records(data)
        except ValueError:
            # Unrelated legacy scene; do not rewrite a format we cannot validate.
            if OLD_PREFAB in data or OLD_MODEL in data:
                raise
            continue
        if not any(OLD_PREFAB in raw or OLD_MODEL in raw for _,_,raw in records):
            continue
        changed,record_changes=reencode_scene(data)
        if record_changes:result[scene]=(changed,f"scene_records:{record_changes}")
    return result


def run(apply=False):
    shared=ROOT/"engine/northstarcpp/resources/sharedAssets"
    requirements=[
        shared/"prefabs/characters/female_urban_01.nprefab",
        shared/"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd",
        shared/"characters/humanoid/skeletons/female_base.ymt",
        shared/"characters/humanoid/variants/female_urban_01/animations/idle.ycd",
    ]
    for required in requirements:
        if not required.is_file():
            raise FileNotFoundError("New native avatar asset missing: "+str(required))
    targets=plan()
    recorded=[]
    for target,(changed,reason) in targets.items():
        before=target.read_bytes()
        if apply:
            backup(target)
            target.write_bytes(changed)
        recorded.append({
            "file":target.relative_to(ROOT).as_posix(),
            "change":reason,
            "source_sha256":hashlib.sha256(before).hexdigest(),
            "result_sha256":hashlib.sha256(changed).hexdigest()
        })
    report={"schema":"northstar.character-prefab-migration.v1",
        "new_prefab":NEW_PREFAB.decode(),"new_model":NEW_MODEL.decode(),
        "changes":len(recorded),"files":recorded,"applied":apply}
    if apply:
        REPORT.parent.mkdir(parents=True,exist_ok=True)
        REPORT.write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")
    return report

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    result=run(apply=args.apply)
    print(json.dumps({"changes":result["changes"],"files":[(x["file"],x["change"]) for x in result["files"]],"applied":args.apply},ensure_ascii=False))

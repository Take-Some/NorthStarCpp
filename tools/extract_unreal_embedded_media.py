#!/usr/bin/env python3
"""Extract integrity-checked original PNG/WAV payloads embedded in UE packages.

Offline and non-destructive: source Unreal packages are never modified.
Cook supported RGB source artwork into native NEF8/YTD, preserving original
dimensions, content hashes, and source paths. Unsupported formats reported.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys
import zlib

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0,str(ROOT))

from tools.dev.pack_png_native_ytd import pack_ytd, png_rgba
from tools.audit_unreal_packages import package_summary

PNG_SIG = b"\x89PNG\r\n\x1a\n"
MAX_CHUNKS = 20000
MAX_PNG = 128 * 1024 * 1024
MAX_WAV = 160 * 1024 * 1024


def png_at(blob: bytes, offset: int):
    if blob[offset:offset+8] != PNG_SIG:
        raise ValueError("Not PNG")
    pos = offset+8
    chunks = 0
    width=height=depth=color=interlace=0
    seen_idat=False
    while True:
        if pos+12>len(blob) or pos-offset>MAX_PNG or chunks>=MAX_CHUNKS:
            raise ValueError("PNG resource exceeds extraction bounds")
        length=struct.unpack_from(">I",blob,pos)[0]
        name=blob[pos+4:pos+8]
        if length>MAX_PNG or pos+12+length>len(blob):
            raise ValueError("PNG chunk exceeds source package")
        if zlib.crc32(blob[pos+4:pos+8+length])!=struct.unpack_from(">I",blob,pos+8+length)[0]:
            raise ValueError("PNG CRC mismatch")
        if chunks==0:
            if name!=b"IHDR" or length!=13:
                raise ValueError("First PNG chunk must be IHDR")
            width,height,depth,color,_,_,interlace=struct.unpack_from(">IIBBBBB",blob,pos+8)
            if not (1<=width<=8192 and 1<=height<=8192):
                raise ValueError("Invalid PNG dimensions")
        if name==b"IDAT":
            seen_idat=True
        pos+=12+length
        chunks+=1
        if name==b"IEND":
            if not seen_idat or length:
                raise ValueError("Invalid PNG trailer")
            return blob[offset:pos],(width,height,depth,color,interlace)


def png_candidates(blob: bytes):
    found=[]
    start=0
    while True:
        index=blob.find(PNG_SIG,start)
        if index<0:break
        start=index+len(PNG_SIG)
        try:
            data,meta=png_at(blob,index)
            found.append((index,data,meta))
        except ValueError:
            continue
        if len(found)>=64:break
    return found


def wave_at(blob: bytes, offset: int):
    if blob[offset:offset+4]!=b"RIFF" or offset+12>len(blob):
        raise ValueError("Not RIFF")
    size=struct.unpack_from("<I",blob,offset+4)[0]
    end=offset+size+8
    if (blob[offset+8:offset+12]!=b"WAVE" or size<36 or
            size>MAX_WAV or end>len(blob)):
        raise ValueError("Invalid RIFF WAVE length")
    pos=offset+12
    seen_fmt=seen_data=False
    while pos+8<=end:
        label=blob[pos:pos+4]
        length=struct.unpack_from("<I",blob,pos+4)[0]
        if pos+8+length>end:
            raise ValueError("Invalid WAVE chunk bounds")
        if label==b"fmt ":
            seen_fmt=length>=16
        elif label==b"data":
            seen_data=length>0
        pos+=8+length+(length&1)
    if not seen_fmt or not seen_data or pos>end+1:
        raise ValueError("Missing WAVE PCM header or samples")
    return blob[offset:end]


def wave_candidates(blob: bytes):
    found=[]
    offset=0
    while True:
        pos=blob.find(b"RIFF",offset)
        if pos<0:break
        offset=pos+4
        try: found.append((pos,wave_at(blob,pos)))
        except ValueError: pass
        if len(found)>=16:break
    return found


def no_overwrite(path: Path, data: bytes):
    path.parent.mkdir(parents=True,exist_ok=True)
    if path.exists():
        if path.read_bytes()!=data:
            raise FileExistsError("An existing converted asset differs: "+str(path))
        return "unchanged"
    with path.open("xb") as stream:
        stream.write(data)
    return "created"


def extract(source: Path, target: Path, *, offset: int=0, limit: int=100) -> dict:
    source=source.resolve()
    target=target.resolve()
    originals=sorted(p for p in (source/"Content").rglob("*.uasset") if p.is_file())
    if not 0<=offset<len(originals) or not 1<=limit<=5000:
        raise ValueError("Invalid extraction batch range")
    report_path=target/"migration"/"embedded_media_report.json"
    report=(json.loads(report_path.read_text("utf-8")) if report_path.exists()
            else {"schema":"northstar.unreal_embedded_media.v1",
                  "source_root":str(source),"files":{}})
    if report["source_root"].casefold()!=str(source).casefold():
        raise ValueError("Source provenance mismatch")
    added=0
    wav_added=0
    unsupported=0
    examined=0
    failed=0
    for file in originals[offset:offset+limit]:
        relative=file.relative_to(source/"Content")
        stem=file.stem
        is_texture=stem.upper().startswith(("T_","TX_"))
        is_audio=("Sounds" in relative.parts and stem.upper().startswith(("A_","S_")))
        if not is_texture and not is_audio:
            continue
        examined+=1
        data=file.read_bytes()
        filehash=hashlib.sha256(data).hexdigest()
        row={"source":"Content/"+relative.as_posix(),"source_sha256":filehash,
             "kind":"texture" if is_texture else "audio","status":"no_embedded_supported_media"}
        try:
            if is_texture:
                candidates=png_candidates(data)
                if not candidates:
                    row["status"]="embedded_png_not_found"
                else:
                    _,png,meta=max(candidates,key=lambda p:(p[2][0]*p[2][1],len(p[1])))
                    width,height,depth,color,interlace=meta
                    row.update(width=width,height=height,bit_depth=depth,
                               png_color_type=color,png_bytes=len(png),
                               png_sha256=hashlib.sha256(png).hexdigest(),
                               embedded_png_candidates=len(candidates))
                    extracted=target/"migration"/"extracted"/"Textures"/relative.with_suffix(".png")
                    no_overwrite(extracted,png)
                    row["extracted_path"]=str(extracted.relative_to(target).as_posix())
                    if depth==8 and color in (0,6) and interlace==0 and max(width,height)<=4096:
                        linear=stem.upper().endswith(("_N","_M","_R","_ORM","_AO","_H"))
                        native=target/"assets"/"textures"/"unreal"/relative.with_suffix(".ytd")
                        payload=pack_ytd([(stem,extracted,linear)])
                        no_overwrite(native,payload)
                        row.update(status="cooked_ytd",
                                   native_path=native.relative_to(target/"assets").as_posix(),
                                   native_sha256=hashlib.sha256(payload).hexdigest())
                        added+=1
                    else:
                        row["status"]="png_extracted_native_color_conversion_pending"
                        unsupported+=1
            elif is_audio:
                candidates=wave_candidates(data)
                if not candidates:
                    row["status"]="embedded_wav_not_found"
                else:
                    _,wav=max(candidates,key=lambda x:len(x[1]))
                    extracted=target/"migration"/"extracted"/"Audio"/relative.with_suffix(".wav")
                    no_overwrite(extracted,wav)
                    row.update(status="wav_extracted_nac_cooking_pending",
                               wav_bytes=len(wav),
                               wav_sha256=hashlib.sha256(wav).hexdigest(),
                               extracted_path=extracted.relative_to(target).as_posix())
                    wav_added+=1
        except Exception as exc:
            row["status"]="error"
            row["error"]=str(exc)[:420]
            failed+=1
        report["files"][relative.as_posix()]=row
    report["complete"]=False
    report["last_batch"]={"offset":offset,"limit":limit,
                           "examined":examined,"cooked_ytd":added,
                           "extracted_wav":wav_added,
                           "unsupported_png":unsupported,"errors":failed}
    report_path.parent.mkdir(parents=True,exist_ok=True)
    report_path.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return {"total_sources":len(originals),"offset":offset,"end":min(offset+limit,len(originals)),
            **report["last_batch"],"report":str(report_path)}


if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--source",type=Path,required=True)
    ap.add_argument("--target",type=Path,required=True)
    ap.add_argument("--offset",type=int,default=0)
    ap.add_argument("--limit",type=int,default=100)
    args=ap.parse_args()
    print(json.dumps(extract(args.source,args.target,offset=args.offset,limit=args.limit),
                     ensure_ascii=False,indent=2))

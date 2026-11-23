#!/usr/bin/env python3
"""Decode verified ORIGINAL Naughty Dog ANIM_RAWCHANNELS TRS streams.

Reads local PC .pak with pointer fixups. The decoded tracks are exact
half-float samples supplied by the GAME (not procedural motion). They are
anonymous 64-bit channels; they are NOT yet mapped to native YMT bone IDs,
and they are NOT a full skeletal ICE decompressor. Reject unsupported
encodings rather than synthesizing missing transforms.

Proven 0x00E2/0x00EA/0x01E2/0x01EA plus static masks with source\nquaternion validation across original PAKs:
  u16 number_of_frames, u16 channel_format=0x00e2, +8 fixed-up data pointer;
  quaternion f16[4], translation f16[3] at first frame,
  constant scale f16[3] immediately following first frame,
  quaternion f16[4], translation f16[3] for each additional frame.
"""
from __future__ import annotations
import argparse,hashlib,json,math,struct,sys
from pathlib import Path
from typing import Any

if __package__:
    from .native_pak import NaughtyDogPak, PakError
    from .native_ice_header import parse_header, IceFormatError
else:
    from native_pak import NaughtyDogPak, PakError
    from native_ice_header import parse_header, IceFormatError

ROOT=Path(__file__).resolve().parents[1]
DEFAULT_PAK=ROOT/"out/tlou2_native/extracted/sp-common/anim-ellie-player-mm-explore.pak"

class NativeRawChannelError(ValueError):
    pass

def qnorm(values):
    return math.sqrt(sum(float(x)*float(x) for x in values))

def read_native_rawchannels(
    pak:NaughtyDogPak, name:str, entry_offset:int|None=None
)->dict[str,Any]:
    # Some original PAKs contain multiple ANIM records with identical
    # display names but distinct source offsets. An explicit PAK-derived
    # entry address disambiguates them without inventing a clip identity.
    matches=[a for a in pak.typed("ANIM") if a["name"]==name and
             (entry_offset is None or a["offset"]==entry_offset)]
    if len(matches)!=1:
        raise NativeRawChannelError(f"Expected one ANIM {name!r}, got {len(matches)}")
    anim=matches[0]["offset"]
    ice=pak.pointer(anim+56)
    ice_size=pak.u32(ice+8)
    pak.require(ice,ice_size)
    blob=pak.data[ice:ice+ice_size]
    try: source_header=parse_header(blob)
    except IceFormatError as exc:
        raise NativeRawChannelError("Invalid referenced source ICE") from exc
    if source_header["kind"]!="compressed_ice_clip":
        raise NativeRawChannelError("ICE source is an external stream reference")
    raw=pak.pointer(anim+64)
    groups=pak.u32(raw)
    if not (1<=groups<=256):
        raise NativeRawChannelError(f"Invalid number of channel groups: {groups}")
    hashes=pak.pointer(raw+8)
    offsets=pak.pointer(raw+16)
    pak.require(hashes,groups*8)
    pak.require(offsets,groups*8)
    result=[]
    occupied=set()
    for index in range(groups):
        group_id=pak.u64(hashes+index*8)
        if group_id in occupied:
            raise NativeRawChannelError("Duplicate original channel hash")
        occupied.add(group_id)
        header=pak.pointer(offsets+index*8)
        frame_count,fmt=pak.unpack("<HH",header)
        if frame_count!=source_header["frame_count"]:
            raise NativeRawChannelError(
                f"RAW {index} {frame_count} frames != ICE {source_header['frame_count']}")
        first=pak.pointer(header+8)
        last=(pak.pointer(offsets+(index+1)*8)
              if index+1<groups else len(pak.data))
        if first>=last or header+16!=first:
            raise NativeRawChannelError("Unexpected original channel allocation")
        row={"group":index,"channel_hash":f"{group_id:016x}",
             "frames":frame_count,"encoding":f"0x{fmt:04x}",
             "source_group_offset":header,"source_data_offset":first}
        # Validated against independent original PAK samples:
        # 00e2: 4xf16 Q + 3xf16 T per frame, static 3xf16 S
        # 00ea: static 4xf16 Q, 3xf16 T per frame, static 3xf16 S
        # 01e2: 4xf32 Q + 3xf32 T per frame, static 3xf32 S
        # 01ea: static 4xf32 Q, 3xf32 T per frame, static 3xf32 S
        # 00f6/01f6: 4xf16/f32 Q per frame, static T and S
        # 00fe/01fe: constant f16/f32 ten-component track
        # First frame always stores all ten source components.
        formats={
            0x00e2:("e",True,True),
            0x00ea:("e",False,True),
            0x00f6:("e",True,False),
            0x01e2:("f",True,True),
            0x01ea:("f",False,True),
            0x01f6:("f",True,False),
            0x00fe:("e",False,False),
            0x01fe:("f",False,False),
        }
        if fmt in formats:
            scalar,animated_q,animated_t=formats[fmt]
            width=2 if scalar=="e" else 4
            stride=(4*int(animated_q)+3*int(animated_t))*width
            size=10*width+(frame_count-1)*stride
            if first+size>last or first+size>len(pak.data):
                raise NativeRawChannelError(
                    f"Truncated source TRS track format {fmt:04x}")
            full=pak.unpack("<10"+scalar,first)
            quaternion=full[:4]
            translation=full[4:7]
            scales=full[7:10]
            if any(not math.isfinite(x) for x in full):
                raise NativeRawChannelError("NaN/Infinity in source first frame")
            sequence=[(*translation,*quaternion,*scales)]
            max_q_error=abs(qnorm(quaternion)-1.0)
            for frame in range(1,frame_count):
                offset=first+10*width+(frame-1)*stride
                if animated_q:
                    quaternion=pak.unpack("<4"+scalar,offset)
                    offset+=4*width
                if animated_t:
                    translation=pak.unpack("<3"+scalar,offset)
                    offset+=3*width
                if any(not math.isfinite(x) for x in (*quaternion,*translation)):
                    raise NativeRawChannelError("NaN/Infinity in original keyframes")
                max_q_error=max(max_q_error,abs(qnorm(quaternion)-1.0))
                sequence.append((*translation,*quaternion,*scales))
            if max_q_error>0.015:
                raise NativeRawChannelError(
                    f"Original channel {index} Q not unit: err={max_q_error:.5f}")
            row.update({
                "kind":("half_trs_animated" if fmt==0x00e2
                        else "float_trs_animated" if fmt==0x01e2
                        else "half_translation_animated" if fmt==0x00ea
                        else "float_translation_animated" if fmt==0x01ea
                        else "half_rotation_animated" if fmt==0x00f6
                        else "float_rotation_animated" if fmt==0x01f6
                        else "half_trs_constant" if fmt==0x00fe
                        else "float_trs_constant"),
                "sample_count":len(sequence),
                "samples":[list(x) for x in sequence],
                "max_quaternion_unit_error":max_q_error,
                "original_qt_scale_bytes":size,
                "raw_sample_sha256":hashlib.sha256(
                    pak.data[first:first+size]).hexdigest(),
                "source_float_precision":"IEEE754 binary16" if scalar=="e"
                                         else "IEEE754 binary32",
                "animated_components":{
                    "quaternion":animated_q,"translation":animated_t,
                    "scale":False,
                }
            })
        else:
            # Reject formats not independently identified; never substitute
            # bind-pose or invented TRS for a source-specific stream.
            row.update({"kind":"unsupported_raw_encoding",
                        "sample_count":0,"samples":None})
        result.append(row)
    return {
        "schema":"northstar.tlou2.native_rawchannels_decoded.v1",
        "clip":name,
        "original_ice_sha256":hashlib.sha256(blob).hexdigest(),
        "original_pak_sha256":hashlib.sha256(pak.data).hexdigest(),
        "source_pak":str(pak.path),
        "ice_codec_version":source_header["codec_version"],
        "frame_count":source_header["frame_count"],
        "sample_rate_hz":source_header["sample_rate_hz"],
        "total_channels":groups,
        "decoded_raw_channels":sum(c["kind"]!="unsupported_raw_encoding" for c in result),
        "fully_decoded_ice":False,
        "skeleton_ycd_ready":False,
        "source_ycd_bone_mapping":"unverified_anonymous_hashes",
        "channels":result,
    }

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--pak",type=Path,default=DEFAULT_PAK)
    ap.add_argument("--clip",default="ellie-mm-explore-idle")
    ap.add_argument("--output",type=Path,help="Private JSON, not a YCD")
    ap.add_argument("--require-full",action="store_true",
                    help="Exit nonzero until ALL ICE skeletal channels are decoded")
    args=ap.parse_args()
    pak=NaughtyDogPak(args.pak)
    doc=read_native_rawchannels(pak,args.clip)
    if args.output:
        output=args.output.resolve()
        # Prevent game-derived source content from leaking into sharedAssets.
        if output.is_relative_to((ROOT/"engine/northstarcpp/resources/sharedAssets").resolve()):
            raise NativeRawChannelError("Original source samples must remain out of runtime")
        output.parent.mkdir(parents=True,exist_ok=True)
        output.write_text(json.dumps(doc,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
    print("DECODED ORIGINAL RAW TRS",args.clip,doc["decoded_raw_channels"],
          "of",doc["total_channels"],"raw channels",
          "frames",doc["frame_count"],
          "ICE full body","NO",
          "bone map","NO")
    for c in doc["channels"]:
        print(" ",c["channel_hash"],c["encoding"],c["kind"],
              "keyframes",c["sample_count"],
              "q_error",round(c.get("max_quaternion_unit_error",0.0),5))
    if args.require_full and not doc["skeleton_ycd_ready"]:
        raise SystemExit(2)
if __name__=="__main__":
    try:main()
    except (PakError,NativeRawChannelError,IceFormatError) as exc:
        print("NATIVE RAW DECODE FAILED:",exc,file=sys.stderr)
        raise SystemExit(2)

#!/usr/bin/env python3
"""Read-only mass-coverage report for native ANIM/RAWCHANNELS decoder.

Attempts every ANIM entry in locally extracted original PAK archives and
records six verified original f16/f32 TRS encodings by clip. No bone retargeting, no YCD.
"""
from __future__ import annotations
from pathlib import Path
from collections import Counter
import argparse,json
from tools.native_pak import NaughtyDogPak,PakError
from tools.native_ice_rawchannels import (
    read_native_rawchannels, NativeRawChannelError
)
from tools.native_ice_header import IceFormatError

ROOT=Path(__file__).resolve().parents[2]
BASE=ROOT/"out/tlou2_native/extracted"
ARCHIVES=(
 "sp-common/anim-ellie-player-mm-explore.pak",
 "sp-common/anim-ellie-player-movement.pak",
 "sp-common/anim-ellie-player-traversal.pak",
 "sp-common/anim-ellie-player-mm-aim.pak",
 "world-forward-base/anim-fob-finding-isaac.pak",
 "world-forward-base/anim-fob-finding-isaac-morgue.pak",
)
def run():
    summary=Counter()
    failure=Counter()
    formats=Counter()
    rows=[]
    for relative in ARCHIVES:
        path=BASE/relative
        if not path.exists():
            failure["archive_missing"]+=1
            continue
        pak=NaughtyDogPak(path)
        clips=pak.typed("ANIM")
        print("PAK",relative,len(clips),"ANIM entries",flush=True)
        for record in clips:
            name=record["name"]
            summary["anim_entries"]+=1
            try:
                report=read_native_rawchannels(pak,name)
            except (NativeRawChannelError,PakError,IceFormatError,
                    KeyError,IndexError,ValueError) as exc:
                failure[type(exc).__name__+": "+str(exc)[:115]]+=1
                continue
            summary["clips_decoded"]+=1
            summary["raw_trs_tracks"]+=report["decoded_raw_channels"]
            summary["raw_trs_frames"]+=sum(c["sample_count"] for c in report["channels"])
            formats.update(c["encoding"] for c in report["channels"])
            rows.append({
                "original_pak":relative,
                "clip":name,
                "frames":report["frame_count"],
                "codec_version":report["ice_codec_version"],
                "raw_groups":report["total_channels"],
                "decoded_original_trs_channels":report["decoded_raw_channels"],
                "decoded_keyframes":sum(c["sample_count"] for c in report["channels"]),
                "complete_skeletal_ice":False
            })
    return {"schema":"northstar.tlou2.native_rawchannel_coverage.v1",
            "archives":list(ARCHIVES),
            "totals":dict(summary),
            "format_distribution":dict(sorted(formats.items())),
            "failures":dict(failure.most_common()),
            "clips":rows,
            "full_body_ycd_exportable":0,
            "note":"Six original RAWCHANNELS encodings; not full compressed ICE or YMT mapping"}

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--output",type=Path,
        default=ROOT/"out/tlou2_native/rawchannel_coverage.json")
    opts=parser.parse_args()
    result=run()
    opts.output.parent.mkdir(parents=True,exist_ok=True)
    opts.output.write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n",
                           encoding="utf8")
    print("TOTALS",result["totals"],flush=True)
    print("FORMAT DISTRIBUTION",result["format_distribution"],flush=True)
    print("FAILURES",result["failures"],flush=True)
if __name__=="__main__":
    main()

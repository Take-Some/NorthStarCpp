#!/usr/bin/env python3
"""Batch-convert every verified original RAWCHANNELS to native YCD v4.

Each result contains *source-derived* f16/f32 TRS samples, original 64-bit
channel hashes and exact PAK+ICE SHA256. No YMT bone ids are guessed. These
are nonplayable original source libraries, NOT replacement runtime clips.
"""
from __future__ import annotations
import argparse,collections,hashlib,json,os,re
from pathlib import Path
from tools.native_pak import NaughtyDogPak
from tools.native_ice_rawchannels import read_native_rawchannels
from tools.native_rawchannels_to_ycd import build,OUT
from tools.dev.audit_native_ice_rawchannel_coverage import BASE,ARCHIVES

def run(output:Path):
 root=output.resolve()
 runtime=(Path(__file__).resolve().parents[2]/
          "engine/northstarcpp/resources/sharedAssets").resolve()
 if root.is_relative_to(runtime):
  raise ValueError("Unmapped originals must not be installed in sharedAssets")
 summary=collections.Counter()
 rows=[]
 excluded=[]
 for relative in ARCHIVES:
  bank=BASE/relative
  pak=NaughtyDogPak(bank)
  group=re.sub(r"[^a-z0-9_-]","_",relative.lower().replace("/","_").replace(".pak",""))
  bank_results=[]
  for index,entry in enumerate(pak.typed("ANIM")):
   try:
    original=read_native_rawchannels(pak,entry["name"])
    if original["decoded_raw_channels"]<1:
     summary["unconverted"]+=1
     excluded.append({"source_pak":relative,"source_index":index,
                      "original_clip":entry["name"],
                      "reason":"No verified decodable RAWCHANNELS",
                      "source_ice_sha256":original["original_ice_sha256"]})
     continue
    # Ensure original names never become arbitrary file paths; store exact
    # source name in authenticated YCD metadata.
    clipid=f"clip_{index:05d}"
    blob,report=build(original,group,clipid)
    path=root/group/(clipid+".ycd")
    path.parent.mkdir(parents=True,exist_ok=True)
    if path.exists() and path.read_bytes()!=blob:
     raise FileExistsError("Original source output collision: "+str(path))
    if not path.exists():
     stage=path.with_suffix(".partial")
     stage.write_bytes(blob)
     os.replace(stage,path)
    summary["files"]+=1
    summary["channels"]+=report["raw_tracks"]
    summary["keyframes"]+=report["frames"]*report["raw_tracks"]
    summary["bytes"]+=len(blob)
    bank_results.append({
     "file":str(path.relative_to(root)).replace("\\","/"),
     "original_clip":entry["name"],"frames":report["frames"],
     "raw_channels":report["raw_tracks"],
     "source_ice_sha256":report["source_sha256"],
     "output_ycd_sha256":report["ycd_sha256"],
     "playable":False})
   except ValueError as exc:
    summary["unsupported"]+=1
    excluded.append({"source_pak":relative,"source_index":index,
                     "original_clip":entry["name"],"reason":str(exc)[:500]})
  rows.extend(bank_results)
  print("PAK",relative,"CONVERTED",len(bank_results),
        "CUMULATIVE",summary["files"],flush=True)
 report={
  "schema":"northstar.tlou2.source_channel_library.v1",
  "format":"NorthStar NEF8/YCD v4 (source channel hashes, NOT bone IDs)",
  "source_exact_rawchannels":True,
  "playable":False,"full_ice_decoded":False,
  "summary":dict(summary),"files":rows,
  "total_original_anim_entries":len(rows)+len(excluded),
  "unconverted_original_anims":excluded
 }
 root.mkdir(parents=True,exist_ok=True)
 (root/"manifest.json").write_text(
    json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
 print("DONE",dict(summary),flush=True)
 return report

def main():
 ap=argparse.ArgumentParser()
 ap.add_argument("--out",type=Path,default=OUT/"library")
 args=ap.parse_args()
 run(args.out)
if __name__=="__main__":main()

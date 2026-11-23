#!/usr/bin/env python3
"""Source-exact RAWCHANNELS -> NorthStar NEF8/YCD v4 source-track archive.

Not playable skeletal YCD v3: 64-bit channel hashes are NOT YMT bone IDs.
Never writes under sharedAssets. Refuses missing/mutated source data.
"""
from __future__ import annotations
import hashlib,json,os,struct,zlib,math
from pathlib import Path
from blake3 import blake3
from tools.native_pak import NaughtyDogPak
from tools.native_ice_rawchannels import read_native_rawchannels

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/"out/tlou2_native/staged_ycd"
SOURCES={
 "ellie":("out/tlou2_native/extracted/sp-common/anim-ellie-player-mm-explore.pak",
  {"idle":"ellie-mm-explore-idle",
   "walk":"ellie-mm-explore-walk-loop-fw",
   "run":"ellie-mm-explore-run-loop-fw",
   "sprint":"ellie-mm-explore-sprint-loop-fw"}),
 "isaac_scene":("out/tlou2_native/extracted/world-forward-base/anim-fob-finding-isaac.pak",
  {"torture_idle":"fob-finding-isaac-isaac-torture-idle--male"})
}

def unpack(blob):
 if len(blob)<64 or blob[:4]!=b"NEF8":raise ValueError("Not NEF8")
 z,sz=struct.unpack_from("<QQ",blob,16)
 if z<1 or sz>64*1024*1024:raise ValueError("Invalid size")
 raw=zlib.decompress(blob[-z:],-15)
 if len(raw)!=sz or blake3(raw).digest()!=blob[32:64]:raise ValueError("Bad YCD checksum")
 meta=json.loads(blob[64:-z].decode("utf8"))
 version,count,table,strings,_,payload=struct.unpack_from("<IIQQQQ",raw)
 if (version,count,table)!=(4,1,48):raise ValueError("Not raw-channel YCD v4")
 tracks,frames=struct.unpack_from("<II",raw,table+16)
 start,size=struct.unpack_from("<QQ",raw,table+40)
 if start<payload or size!=tracks*(8+frames*40) or start+size>len(raw):
  raise ValueError("Malformed source-track extent")
 hashes=list(struct.unpack_from("<"+"Q"*tracks,raw,start))
 matrix=[[] for _ in range(tracks)]
 start+=8*tracks
 for frame in range(frames):
  for j in range(tracks):
   matrix[j].append(list(struct.unpack_from("<10f",raw,start+40*(frame*tracks+j))))
 return meta,hashes,matrix,frames

def build(doc,slug,name):
 if doc["fully_decoded_ice"] or doc["skeleton_ycd_ready"]:
  raise ValueError("Source-track archive cannot claim full ICE decode")
 chosen=[x for x in doc["channels"] if x["samples"] is not None]
 if not chosen or len(chosen)!=doc["decoded_raw_channels"]:
  raise ValueError("No verified raw channels")
 count=len(chosen);frames=doc["frame_count"];rate=doc["sample_rate_hz"]
 hashes=[int(x["channel_hash"],16) for x in chosen]
 payload=bytearray(struct.pack("<"+"Q"*count,*hashes))
 for i in range(frames):
  for channel in chosen:
   sample=channel["samples"][i]
   if len(sample)!=10 or not all(math.isfinite(v) for v in sample):
    raise ValueError("Invalid original TRS")
   payload.extend(struct.pack("<10f",*sample))
 string=name.encode("ascii")+b"\x00"
 off=(112+len(string)+15)&~15
 body=bytearray(off)
 struct.pack_into("<IIQQQQ",body,0,4,1,48,112,0,off)
 body[112:112+len(string)]=string
 struct.pack_into("<II",body,64,count,frames)
 struct.pack_into("<ff",body,72,(frames-1)/rate if frames>1 else 1/rate,rate)
 struct.pack_into("<I",body,80,0)
 struct.pack_into("<QQ",body,88,off,len(payload))
 body.extend(payload)
 meta={
  "schema":"newengine.asset.list_file.header_metadata",
  "content_kind":"ycd_original_source_rawchannels",
  "logical_path":f"original/{slug}/{name}.ycd",
  "source_format":"NaughtyDog.ANIM_RAWCHANNELS",
  "source_pak_sha256":doc["original_pak_sha256"],
  "source_ice_sha256":doc["original_ice_sha256"],
  "original_clip":doc["clip"],
  "source_encoding":[x["encoding"] for x in chosen],
  "source_raw_sha256":[x["raw_sample_sha256"] for x in chosen],
  "source_channel_hashes":[x["channel_hash"] for x in chosen],
  "missing_source_hashes":[x["channel_hash"] for x in doc["channels"] if x["samples"] is None],
  "joint_binding":"unverified","fully_decoded_ice":False,"playable":False,
  "entries":[{"name":name,"dependencies":[]}]
 }
 compressed=zlib.compress(bytes(body),9,wbits=-15)
 hdr=bytearray(64);hdr[:4]=b"NEF8"
 struct.pack_into("<BBHHHIQQ",hdr,4,2,6,11,7,2,1,len(compressed),len(body))
 hdr[32:64]=blake3(bytes(body)).digest()
 result=bytes(hdr)+json.dumps(meta,separators=(",",":")).encode("utf8")+compressed
 check,ids,tracks,n=unpack(result)
 if n!=frames or ids!=hashes or tracks!=[c["samples"] for c in chosen]:
  raise ValueError("Original YCD v4 roundtrip failed")
 return result,{"slug":slug,"name":name,"frames":frames,"raw_tracks":count,
  "source_sha256":doc["original_ice_sha256"],
  "ycd_sha256":hashlib.sha256(result).hexdigest(),
  "playable":False}

def main():
 OUT.mkdir(parents=True,exist_ok=True)
 reports=[]
 for slug,(file,clips) in SOURCES.items():
  source=NaughtyDogPak(ROOT/file)
  for name,original in clips.items():
   doc=read_native_rawchannels(source,original)
   data,row=build(doc,slug,name)
   target=OUT/slug/(name+".ycd")
   if not target.resolve().is_relative_to(OUT.resolve()):raise ValueError("Unsafe output")
   target.parent.mkdir(parents=True,exist_ok=True)
   if target.exists() and target.read_bytes()!=data:
    raise FileExistsError("Staging collision "+str(target))
   if not target.exists():
    tmp=target.with_suffix(".partial")
    tmp.write_bytes(data)
    os.replace(tmp,target)
   row["output"]=str(target)
   reports.append(row)
   print("STAGED",slug,name,row["frames"],"frames",row["raw_tracks"],"original channels")
 (OUT/"manifest.json").write_text(json.dumps({
   "schema":"northstar.original_source_ycd_staging.v1",
   "format":"NEF8 YCD v4 (unmapped source channels)",
   "playable":False,"full_body_ycd":False,"clips":reports
 },ensure_ascii=False,indent=2)+"\n",encoding="utf8")
 print("TOTAL",len(reports),"source-derived YCD v4 files, no runtime overwrite")
if __name__=="__main__":main()

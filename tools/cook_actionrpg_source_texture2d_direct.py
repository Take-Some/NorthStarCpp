#!/usr/bin/env python3
"""Rebuild original ActionRPG Texture2D native YTDs from Unreal TextureExporterPNG.
No thumbnail PNGs, invented resolution, or resampling. Original UE sRGB
is preserved; backups plus SHA-256 protect previously imported resources.
"""
import argparse,hashlib,json,os,shutil,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.dev.pack_png_native_ytd import pack_ytd,png_rgba
P=ROOT.parent/"Projects/ActionRPG_NorthStar";A=P/"assets";M=P/"migration"
SOURCE=M/"original_texture2d_export_report.json"
MEDIA=M/"embedded_media_report.json"
AUDIT=M/"texture2d_full_resolution_cook_report.json"
BACKUP=M/"backups_before_source_resolution_textures"
def sha(raw):return hashlib.sha256(raw).hexdigest()
def main():
 ap=argparse.ArgumentParser()
 ap.add_argument("--start",type=int,default=0)
 ap.add_argument("--limit",type=int,default=48)
 ap.add_argument("--apply",action="store_true")
 args=ap.parse_args()
 originals=json.loads(SOURCE.read_text("utf8"))
 media=json.loads(MEDIA.read_text("utf8"))
 if originals.get("total_source_texture2d")!=194 or len(originals["images"])!=194:
  raise ValueError("Original Unreal Texture2D source export incomplete")
 if len([x for x in media["files"].values()if x.get("status")=="cooked_ytd"])!=194:
  raise ValueError("Previous native source YTD inventory incomplete")
 files=sorted(originals["images"].items())
 if args.start<0 or args.limit<1 or args.start>len(files):
  raise ValueError("Invalid original texture migration batch")
 records=[]
 for source,item in files[args.start:args.start+args.limit]:
  if item["status"]!="exported":
   raise ValueError("Original texture failed Unreal export "+source)
  png=M/item["file"]
  raw=png.read_bytes()
  if sha(raw)!=item["png_sha256"]:
   raise ValueError("Original source PNG changed: "+source)
  width,height=struct.unpack_from(">II",raw,16)
  if [width,height]!=item["exported_resolution"]:
   raise ValueError("Original PNG resolution changed: "+source)
  relative=source.removeprefix("/Game/")+".uasset"
  if relative not in media["files"]:
   raise ValueError("Original source package missing from YTD inventory: "+relative)
  prev=media["files"][relative]
  if prev["status"]!="cooked_ytd":
   raise ValueError("Missing source texture in original YTD inventory")
  path=A/prev["native_path"]
  if not path.is_file() or sha(path.read_bytes())!=prev["native_sha256"]:
   raise ValueError("Previously cooked YTD independently modified "+str(path))
  if width>4096 or height>4096:
   raise ValueError("Source exceeds native original RGBA8 texture bounds")
  srgb=item["srgb"]=="True"
  entry=Path(source).name
  payload=pack_ytd([(entry,png,not srgb)])
  records.append((source,relative,item,prev,path,payload))
 if not args.apply:
  print(json.dumps({"preflight":"PASS","batch":args.start,
    "verified_source_textures":len(records),
    "would_replace":sum(sha(r[4].read_bytes())!=sha(r[5])for r in records)},indent=2))
  return
 manifest=json.loads(AUDIT.read_text("utf8")) if AUDIT.is_file() else {
  "schema":"northstar.actionrpg.full_original_texture2d.v1",
  "source_texture_count":194,"textures":{}}
 BACKUP.mkdir(parents=True,exist_ok=True)
 for source,relative,item,prev,path,payload in records:
  backup=BACKUP/prev["native_path"]
  backup.parent.mkdir(parents=True,exist_ok=True)
  existing=path.read_bytes()
  if backup.exists():
   if backup.read_bytes()!=existing:
    raise FileExistsError("Original YTD backup has different data: "+str(backup))
  else:shutil.copy2(path,backup)
 for source,relative,item,prev,path,payload in records:
  if sha(path.read_bytes())!=sha(payload):
   tmp=path.with_name(path.name+".full_ue.tmp")
   if tmp.exists():raise FileExistsError("Unclean original YTD temporary file")
   try:
    tmp.write_bytes(payload);os.replace(tmp,path)
   finally:
    if tmp.exists():tmp.unlink()
  prev["prior_embedded_png_size"]=[prev["width"],prev["height"]]
  prev["width"],prev["height"]=item["exported_resolution"]
  prev["native_sha256"]=sha(payload)
  prev["original_unreal_export_png_sha256"]=item["png_sha256"]
  prev["original_unreal_source_pixel_size"]=item["exported_resolution"]
  prev["original_unreal_built_size"]=item["native_resolution"]
  prev["original_unreal_srgb"]=item["srgb"]
  prev["original_texture_source"]="Unreal TextureExporterPNG"
  manifest["textures"][source]={
   "source_png":item["file"],"original_source_png_sha256":item["png_sha256"],
   "original_source_pixel_size":item["exported_resolution"],
   "original_unreal_built_size":item["native_resolution"],
   "srgb":item["srgb"],"native_ytd":prev["native_path"],
   "native_ytd_sha256":sha(payload),
   "previous_png_resolution":prev["prior_embedded_png_size"]}
 MEDIA.write_text(json.dumps(media,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
 manifest["converted_texture_count"]=len(manifest["textures"])
 manifest["original_unreal_source_vs_built_size_disagreements"]=sum(
  x["original_source_pixel_size"]!=x["original_unreal_built_size"]
  for x in manifest["textures"].values())
 AUDIT.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
 print(json.dumps({"status":"SOURCE_TEXTURE_YTD_REPLACED","batch_start":args.start,
  "converted":len(records),"all_converted":len(manifest["textures"]),
  "original_source_vs_built_disagreements":
    manifest["original_unreal_source_vs_built_size_disagreements"]},indent=2))
if __name__=="__main__":main()

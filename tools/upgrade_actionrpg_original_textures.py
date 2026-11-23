#!/usr/bin/env python3
"""Recook all 194 native YTD from ORIGINAL UE TextureExporterPNG outputs.

Unreal-derived pixel source, source Texture2D sRGB property, unchanged VFS
texture entry aliases. Back up every modified YTD and keep source intact.
Unlike extracting embedded PNG chunks, this exports Texture2D source pixels.
"""
from pathlib import Path
import hashlib,json,sys
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.dev.pack_png_native_ytd import pack_ytd
P=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
M=P/"migration";A=P/"assets"
ue=json.loads((M/"ue_original_texture_export.json").read_text("utf8"))["files"]
source=(P.parent/"ActionRPG_UE5-main"/"Content")
media_file=M/"embedded_media_report.json"
media=json.loads(media_file.read_text("utf8"))
upgrade_file=M/"visual_fidelity_texture_upgrade.json"
upgrade=(json.loads(upgrade_file.read_text("utf8")) if upgrade_file.exists()
         else {"schema":"northstar.actionrpg.original_unreal_texture_upgrade.v1",
               "source":"Unreal Engine 5.8 TextureExporterPNG from pristine isolated content workcopy",
               "textures":{}})
assert len(ue)==194 and len([r for r in media["files"].values()
                            if r.get("status")=="cooked_ytd"])==194
for source_name,entry in sorted(ue.items()):
 old_rel=source_name.removeprefix("/Game/")+".uasset"
 old_meta=media["files"][old_rel]
 orig=source/old_rel
 expected=old_meta["source_sha256"]
 if hashlib.sha256(orig.read_bytes()).hexdigest()!=expected:
  raise ValueError("Original repository uasset hash mismatch: "+old_rel)
 if entry["status"]=="error":
  raise ValueError("Original Unreal Source PNG export error: "+source_name)
 png=M/entry["path"]
 if hashlib.sha256(png.read_bytes()).hexdigest()!=entry["png_sha256"]:
  raise ValueError("Unreal Source PNG SHA mismatch: "+source_name)
 linear=entry["source_srgb"]=="False"
 if entry["source_srgb"] not in ("True","False"):
  raise ValueError("Original Unreal Texture2D sRGB setting unavailable")
 stem=Path(old_rel).stem
 new_blob=pack_ytd([(stem,png,linear)])
 dest=A/old_meta["native_path"]
 old_blob=dest.read_bytes()
 old_hash=hashlib.sha256(old_blob).hexdigest()
 new_hash=hashlib.sha256(new_blob).hexdigest()
 backup=M/"backups_before_true_texture_export"/old_meta["native_path"]
 if old_hash!=new_hash:
  backup.parent.mkdir(parents=True,exist_ok=True)
  if not backup.exists():backup.write_bytes(old_blob)
  if old_hash!=hashlib.sha256(backup.read_bytes()).hexdigest() and new_hash!=old_hash:
   raise ValueError("Texture modified independently after original backup: "+str(dest))
  temp=dest.with_name(dest.name+".source_upgrade_temp")
  temp.write_bytes(new_blob)
  temp.replace(dest)
 assert hashlib.sha256(dest.read_bytes()).hexdigest()==new_hash
 row={"original_asset":source_name,"ue_runtime_width":entry["width"],
      "ue_runtime_height":entry["height"],
      "unreal_png_width":entry["export_width"],
      "unreal_png_height":entry["export_height"],
      "previous_embedded_width":old_meta["width"],
      "previous_embedded_height":old_meta["height"],
      "ue_srgb":not linear,"native_linear":linear,
      "png_sha256":entry["png_sha256"],
      "native_ytd":old_meta["native_path"],
      "old_ytd_sha256":old_meta.get("original_embedded_native_sha256",old_hash),
      "native_ytd_sha256":new_hash,
      "changed":old_hash!=new_hash}
 upgrade["textures"][source_name]=row
 old_meta.setdefault("original_embedded_native_sha256",old_meta["native_sha256"])
 old_meta["native_sha256"]=new_hash
 old_meta["ue_original_exported_png_sha256"]=entry["png_sha256"]
 old_meta["ue_original_exported_png_path"]=entry["path"]
 old_meta["ue_original_exported_width"]=entry["export_width"]
 old_meta["ue_original_exported_height"]=entry["export_height"]
 old_meta["source_texture_srgb"]=entry["source_srgb"]
 if len(upgrade["textures"])%12==0 or len(upgrade["textures"])==194:
  upgrade["total"]=194
  upgrade["completed"]=len(upgrade["textures"])
  upgrade_file.write_text(json.dumps(upgrade,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
  media_file.write_text(json.dumps(media,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
print(json.dumps({
 "total":len(upgrade["textures"]),
 "recooked":sum(x["changed"]for x in upgrade["textures"].values()),
 "source_srgb":sum(x["ue_srgb"]for x in upgrade["textures"].values()),
 "texture_report":str(upgrade_file)},ensure_ascii=False))

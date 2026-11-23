#!/usr/bin/env python3
"""Reproducible original Cyberpunk 2077 2-hand pistol motion importer.

Source-backed; does not invent joint keys or re-write imported root motion.
The active aim clip is an original Panam two-hand pistol aim on woman_base.rig.
Keep original game resources in the private workspace (not redistributable).
"""
from __future__ import annotations
import argparse,hashlib,json,os,shutil,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa import import_original_female_motion as base
SOURCE=ROOT.parent/"TMP/OriginalPistolGrip"
STAGE=ROOT.parent/"TMP/OriginalPistolNative"
V=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/humanoid/variants/female_urban_01"
# Native alias -> (source package, exact original clip).
ORIGINAL={
 "pistol_aim":("panam__stand__2h_pistol_aim__01",
     "panam__stand__2h_pistol_aim__01"),
 "pistol_fingers":("generic_female_average_work__stand__2h_pistol_fingers__01",
     "stand__2h_pistol_fingers__01"),
 "pistol_range_aim":("generic_female_average_work__stand_shoot_range__2h_pistol_aim__01",
     "stand_shoot_range__2h_pistol_aim__01"),
 "pistol_fire_body":("generic_female_average_work__stand_shoot_range__2h_pistol_aim__01",
     "stand_shoot_range__2h_pistol_aim__01__shoot__01"),
 "pistol_reload_body":("generic_female_average_work__stand_shoot_range__2h_pistol_aim__01",
     "stand_shoot_range__2h_pistol_aim__01__reload__01")
}
def copy(src,dst):
 dst.parent.mkdir(parents=True,exist_ok=True)
 tmp=dst.with_name(dst.name+".original_pistol_pending")
 shutil.copy2(src,tmp)
 os.replace(tmp,dst)
def main():
 ap=argparse.ArgumentParser()
 ap.add_argument("--apply",action="store_true")
 args=ap.parse_args()
 STAGE.mkdir(parents=True,exist_ok=True)
 base.SOURCE=SOURCE
 names,bind=base.binder()
 cache={}
 for package,_ in ORIGINAL.values():
  if package not in cache:cache[package]=base.checked_source(package,names)
 report={"schema":"northstar.female-original-pistol-grip.v1",
         "skeleton":"characters/humanoid/skeletons/female_base.ymt",
         "rig":"base\\characters\\base_entities\\woman_base\\woman_base.rig",
         "source_archive":"basegame_4_animation.archive",
         "active_original_aim":"pistol_aim",
         "target_hand_use":"two-handed single pistol",
         "original_joint_keys_unmodified":True,
         "source_rig_joint_count":len(names),
         "gpu_visual_acceptance":False,
         "clips":[]}
 for state,(package,clip) in ORIGINAL.items():
  packed,prov=base.convert(state,package,clip,cache[package],bind)
  (STAGE/(state+".ycd")).write_bytes(packed)
  report["clips"].append(prov)
 (STAGE/"pistol_motion_audit.json").write_text(
  json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
 if args.apply:
  backup=STAGE/"backup_previous_pistol_clips"
  backup.mkdir(exist_ok=True)
  for state in ORIGINAL:
   dst=V/"animations"/(state+".ycd")
   if dst.exists() and not (backup/dst.name).exists():copy(dst,backup/dst.name)
   copy(STAGE/(state+".ycd"),dst)
  copy(STAGE/"pistol_motion_audit.json",V/"pistol_motion_audit.json")
  provenance=V/"source/original_pistol_motion"
  # Keep on-disk paths below Windows MAX_PATH; audit preserves original
  # archive names and SHA-256 so shortened filenames are unambiguous.
  short={
   "panam__stand__2h_pistol_aim__01":"panam_2h",
   "generic_female_average_work__stand__2h_pistol_fingers__01":"female_fingers",
   "generic_female_average_work__stand_shoot_range__2h_pistol_aim__01":"female_range"}
  for name in cache:
   for suffix in (".anims",".anims.json"):
    copy(SOURCE/(name+suffix),provenance/(short[name]+suffix))
 print(json.dumps({"ok":True,"applied":args.apply,
       "clips":[{"alias":p["state"],"original":p["source_clip"],
                 "frames":p["source_original_frames"],
                 "sha256":p["new_ycd_sha256"][:14]} for p in report["clips"]]},
       ensure_ascii=False))
if __name__=="__main__":main()

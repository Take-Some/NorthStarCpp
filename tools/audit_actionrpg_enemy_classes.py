#!/usr/bin/env python3
"""Audit source Unreal wave enemies by reading ORIGINAL UAsset strings.
Unresolved per-wave class indexes are deliberately not invented."""
import hashlib,json,re
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
SRC=ROOT.parent/"Projects/ActionRPG_UE5-main/Content"
P=ROOT.parent/"Projects/ActionRPG_NorthStar"
ROSTER=[
 ("NPC_Goblin_Level_01","Blueprints/NPC/NPC_Goblin_Level_01.uasset",
 "Enemy__Enemy_Gruntling_Guardian__SK_Exodus_Gruntling","SK_Exodus_Gruntling"),
 ("NPC_Goblin_Level_02","Blueprints/NPC/NPC_Goblin_Level_02.uasset",
 "Enemy__Enemy_Gruntling_Guardian__SK_Gruntling_Guardian","SK_Gruntling_Guardian"),
 ("NPC_Goblin_Level_03","Blueprints/NPC/NPC_Goblin_Level_03.uasset",
 "Enemy__Enemy_Gruntling_Guardian__SK_Gruntling_Avalanche","SK_Gruntling_Avalanche"),
 ("NPC_SpiderBoss","Blueprints/Boss/NPC_SpiderBoss.uasset",
 "Enemy__Enemy_Great_Spider__SK_Greater_Spider","SK_Greater_Spider")]
def read(path):
 raw=(SRC/path).read_bytes()
 names={x.decode('utf8','replace')for x in re.findall(rb'[\x20-\x7e]{4,}',raw)}
 return raw,names
wave,names=read("Blueprints/Progression/WavesProgression.uasset")
_,base=read("Blueprints/NPC/NPC_GoblinBP.uasset")
entries=[]
for name,asset,stem,mesh in ROSTER:
 raw,strings=read(asset)
 if name+"_C" not in names:raise ValueError("Missing original wave class "+name)
 if mesh not in strings and not (name=="NPC_Goblin_Level_02" and mesh in base):
  raise ValueError("Original class mesh reference not found "+name)
 native="characters/unreal/models/"+stem+".ydd"
 if not (P/"assets"/native).is_file():raise FileNotFoundError(native)
 entries.append({"unreal_blueprint_class":name+"_C","source_file":asset,
  "source_sha256":hashlib.sha256(raw).hexdigest(),
  "original_mesh":mesh,"native_original_ydd":native,
  "source_class_and_mesh_verified":True})
out={"schema":"northstar.actionrpg.enemy_roster_source.v1",
 "wave_progression_sha256":hashlib.sha256(wave).hexdigest(),
 "source_wave_class_refs_verified":True,
 "per_wave_class_assignment_recovered":False,
 "spawner_to_enemy_class_assignment_recovered":False,
 "enemies":entries}
f=P/"migration"/"original_enemy_class_roster.json"
f.write_text(json.dumps(out,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
print(json.dumps({"verified_original_enemy_classes":len(entries),"output":str(f)},ensure_ascii=False))

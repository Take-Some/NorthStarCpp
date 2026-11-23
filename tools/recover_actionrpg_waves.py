#!/usr/bin/env python3
"""Recover exact original ActionRPG UE WaveProgression Blueprint class arrays.

UE5.8 content-only clone exports UClass references as None; source UAsset
still preserves package index references. Original project stays untouched.
"""
import hashlib,json,struct
from pathlib import Path
R=Path(__file__).resolve().parents[1]
B=R.parent/"Projects"
SOURCE=B/"ActionRPG_UE5-main/Content/Blueprints/Progression/WavesProgression.uasset"
P=B/"ActionRPG_NorthStar"
OUT=P/"migration/original_waves_source_extraction.json"
COOK=P/"assets/data/actionrpg_original_waves.json"
def n32(b,p):return struct.unpack_from("<i",b,p)[0]
def unpack_source(data):
 if data[:4]!=bytes.fromhex("c1832a9e"):raise ValueError("Unknown Unreal asset tag")
 count=n32(data,0x51);off=n32(data,0x55)
 if count!=34 or not 0<off<len(data):raise ValueError("Unexpected FNameMap")
 names=[]
 for k in range(count):
  size=n32(data,off);off+=4
  if not 1<=size<=384 or off+size+4>len(data) or data[off+size-1]!=0:
   raise ValueError("Malformed original FName")
  names.append(data[off:off+size-1].decode("utf8"));off+=size+4
 if names[21]!="ObjectProperty" or names[16]!="None":raise ValueError("Changed FName indexes")
 imports=n32(data,0x8e);at=n32(data,0x92)
 if imports!=15 or at!=off:raise ValueError("Unexpected FObjectImport map")
 classes={}
 for i in range(imports):
  cp,cpnum,cn,cnnum,outer,obj,objnum=struct.unpack_from("<7i",data,at+i*28)
  if min(cp,cn,obj)<0 or max(cp,cn,obj)>=len(names):raise ValueError("Bad import FName")
  if names[cn]=="BlueprintGeneratedClass":
   classes[-i-1]=names[obj]
 expected={"NPC_Goblin_Level_01_C","NPC_Goblin_Level_02_C",
  "NPC_Goblin_Level_03_C","NPC_SpiderBoss_C"}
 if set(classes.values())!=expected:raise ValueError("Missing original imported classes")
 return names,classes
def decode_groups(data,classes):
 marker=struct.pack("<II",21,0)+b"\0"
 found=[]
 for at in range(2240,len(data)-20):
  if not data.startswith(marker,at):continue
  count=n32(data,at+9)
  if not 1<=count<=20:continue
  end=at+13+count*4
  if end+8>len(data) or data[end:end+8]!=struct.pack("<II",16,0):continue
  refs=struct.unpack_from("<"+str(count)+"i",data,at+13)
  if not all(ref in classes for ref in refs):continue
  found.append({"byte_offset":at,"package_indices":list(refs),
                "enemies":[classes[ref]for ref in refs]})
 if len(found)!=16:raise ValueError("Expected exactly 16 serialized source spawn groups")
 return found
def main():
 data=SOURCE.read_bytes()
 names,classes=unpack_source(data)
 all_groups=decode_groups(data,classes)
 old=json.loads((P/"assets/data/actionrpg_original_gameplay.json").read_text("utf8"))
 original=old["wave_spawns"]
 roster=json.loads((P/"migration/original_enemy_class_roster.json").read_text("utf8"))
 known={x["unreal_blueprint_class"]for x in roster["enemies"]}
 if len(original)!=5 or [len(x["groups"])for x in original]!=[3,3,4,3,3]:
  raise ValueError("Source Unreal DataTable row count changed")
 cursor=0;waves=[]
 for row in original:
  groups=[]
  for group in row["groups"]:
   decoded=all_groups[cursor];cursor+=1
   if len(decoded["enemies"])!=group["count"] or not set(decoded["enemies"])<=known:
    raise ValueError("Serialized source FPackageIndex contradicts Unreal DataTable")
   groups.append({"count":len(decoded["enemies"]),"enemies":decoded["enemies"]})
  waves.append({"name":row["name"],"duration_seconds":row["duration_seconds"],"groups":groups})
 if waves[3]["groups"][2]["enemies"][-1]!="NPC_SpiderBoss_C":
  raise ValueError("Source Spider Boss reference no longer matches Wave 4")
 signature=hashlib.sha256(data).hexdigest()
 audit={"schema":"northstar.actionrpg.unreal_exact_waves_audit.v1",
        "source":str(SOURCE),"sha256":signature,"name_count":len(names),
        "source_class_import_indices":classes,"serialized_groups":all_groups,
        "waves":waves,"binary_class_references_recovered":True,
        "original_unreal_cpp_class_required_for_UE_python_data_export":True}
 cooked={"schema":"northstar.actionrpg.exact_source_waves.v1",
         "source_waves_uasset_sha256":signature,"verified_exact_source_classes":True,
         "waves":waves}
 OUT.write_text(json.dumps(audit,ensure_ascii=False,indent=2)+"\n","utf8")
 COOK.write_text(json.dumps(cooked,ensure_ascii=False,indent=2)+"\n","utf8")
 print(json.dumps({"source_waves":len(waves),"groups":cursor,
  "enemies":sum(g["count"]for w in waves for g in w["groups"]),
  "boss_wave":next(w["name"]for w in waves if any("NPC_SpiderBoss_C" in g["enemies"]for g in w["groups"])),
  "output":str(COOK)},ensure_ascii=False))
if __name__=="__main__":main()

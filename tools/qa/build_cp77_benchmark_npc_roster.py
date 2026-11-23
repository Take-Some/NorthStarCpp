#!/usr/bin/env python3
"""Build source-faithful CP2077 benchmark NPC roster and delivery readiness report.

Original community phases, appearance IDs and workspot NodeRefs are retained.
No inferred spawning coordinates, skeleton selection or substitute animation.
"""
import argparse,hashlib,json,struct,zlib,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.import_cp77_humanoid_rigs import decode
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
COMMUNITY=PROJECT/"benchmark_game_original/base/streaming/test/benchmark/communities/benchmark_com.community.json"
SECTOR=ROOT/"out/qa/cp77_opt_round7/world_marker_source/raw/base/worlds/03_night_city/_compiled/default/always_loaded_0.streamingsector.json"
OUT=PROJECT/"assets/characters/cp77/benchmark_npc_roster.json"
AUDIT=ROOT/"out/qa/cp77_npc_source_inventory/npc_import_readiness.json"
def name(v):return v.get("$value","") if isinstance(v,dict) else ""
def verify_ycd(path):
 b=path.read_bytes()
 if len(b)<64 or b[:4]!=b"NEF8" or struct.unpack_from("<H",b,6)[0]!=11:
  raise ValueError("Not a native NEF8/YCD: "+str(path))
 length,size=struct.unpack_from("<QQ",b,16)
 if not 0<length<len(b)-64 or not 0<size<64_000_000:
  raise ValueError("Unsafe YCD byte count")
 raw=zlib.decompress(b[-length:],-15)
 if len(raw)!=size:raise ValueError("Incorrect YCD decoded length")
 version,entries,table,strings,_,payload=struct.unpack_from("<IIQQQQ",raw,0)
 if version!=3 or entries!=1 or table!=48:raise ValueError("Unsupported YCD")
 count,frames=struct.unpack_from("<II",raw,64)
 start,bytes_count=struct.unpack_from("<QQ",raw,88)
 if count!=71 or frames<2 or bytes_count!=count*(4+40*frames) or start+bytes_count!=len(raw):
  raise ValueError("Unmatched native YCD tracks")
 return {"frames":frames,"joint_tracks":count,"sha256":hashlib.sha256(b).hexdigest()}
def run():
 original=COMMUNITY.read_bytes()
 base=json.loads(original)["Data"]["RootChunk"]["communityTemplate"]["Data"]
 cooked=json.loads(SECTOR.read_text(encoding="utf8"))["Data"]["RootChunk"]
 references=[name(v) for v in cooked.get("nodeRefs",[])]
 known=set(references)
 groups={}
 for i,entry in enumerate(base["entries"]):
  raw=entry["Data"];key=name(raw["entryName"])
  if not key or key in groups:raise ValueError("Non-unique original NPC spawn name")
  phases=[]
  for phase in raw["phases"]:
   a=phase["Data"]; periods=[]
   for period in a.get("timePeriods",[]):
    spots=[name(v) for v in period.get("spotNodeRefs",[])]
    periods.append({"day_period":period.get("hour"),"quantity":period.get("quantity"),
                    "workspot_node_refs":spots,
                    "source_registered_workspots":[sum(v.endswith("/"+s) for v in known)==1 for s in spots]})
   phases.append({"phase_name":name(a["phaseName"]),
                  "source_appearance_names":[name(v) for v in a.get("appearances",[])],
                  "periods":periods})
  groups[key]={"source_entry_index":i,"name":key,
      "character_record_id":name(raw["characterRecordId"]),
      "source_phases":phases,
      "world_transform":None,"world_transform_verified":False,
      "tweakdb_character_entity_path":None,
      "source_rig":None,"rig_binding_verified":False,
      "source_skinned_model":None,
      "original_animation_set":None,
      "runtime_skinned_animation_verified":False}
 rigs={}
 for slug in ("man_base","woman_base","man_big"):
  src=PROJECT/"assets/characters/cp77/rigs"/(slug+".ymt")
  if not src.is_file():raise FileNotFoundError(src)
  nodes=decode(src.read_bytes()).findall("./Skeleton/Joint")
  if len(nodes)!=71:raise ValueError("Incomplete native source rig")
  rigs[slug]={"ymt_asset":"characters/cp77/rigs/"+slug+".ymt",
              "joints":len(nodes),"sha256":hashlib.sha256(src.read_bytes()).hexdigest()}
 motions={}
 root=PROJECT/"assets/animations/cp77"
 for path in sorted(root.rglob("*.ycd")):
  data=verify_ycd(path)
  rel=path.relative_to(PROJECT/"assets").as_posix()
  motions[rel]=data
 source_spawner=[(i,n.get("Data",{})) for i,n in enumerate(cooked["nodes"])
  if n.get("Data",{}).get("debugName",{}).get("$value")=="{benchmark_community}"]
 spawner={"transform_verified":False}
 if len(source_spawner)==1 and sum(v.endswith("/#benchmark_community") for v in known)==1:
  idx,obj=source_spawner[0]
  poses=[v for v in cooked["nodeData"]["Data"] if int(v.get("nodeIdx",-1))==idx]
  if len(poses)==1:
   spawner={"transform_verified":True,
     "world_transform_red4":poses[0]["transform"],
     "world_global_node_id":poses[0].get("globalNodeId",{}).get("hash"),
     "source_node_index":idx,"source_sector_sha256":hashlib.sha256(SECTOR.read_bytes()).hexdigest()}
 spots=[ok for e in groups.values() for phase in e["source_phases"]
        for period in phase["periods"] for ok in period["source_registered_workspots"]]
 manifest={"schema":"northstar.cp77.original-benchmark-npc-roster.v1",
  "source_community":str(COMMUNITY.relative_to(PROJECT)),
  "source_sha256":hashlib.sha256(original).hexdigest(),
  "community_activation_node_ref":"#benchmark_community",
  "source_spawner":spawner,"npc_count":len(groups),"npcs":list(groups.values()),
  "available_native_source_rigs":rigs,"available_native_original_motion_clips":motions,
  "source_workspot_references_verified":sum(spots),
  "source_workspot_references_total":len(spots),
  "missing_source_character_bindings":len(groups),
  "source_character_appearance_materials_verified":False,
  "original_skeletal_npc_runtime_verified":False,
  "visual_parity_verified":False,
  "note":"CharacterRecord->template, per-NPC workspot transform, YDD skin binding and active animation graph must be resolved before spawn."}
 OUT.parent.mkdir(parents=True,exist_ok=True)
 OUT.write_text(json.dumps(manifest,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
 report={"schema":"northstar.cp77.original-npc-readiness.v1",
   "status":"BLOCKED_PENDING_NATIVE_SKIN_AND_CHARACTER_BINDING",
   "original_benchmark_npc_count":len(groups),
   "original_community_workspot_refs":len(spots),
   "registered_workspot_node_refs":sum(spots),
   "source_spawner_verified":spawner["transform_verified"],
   "source_rigs_converted":len(rigs),
   "native_ycd_original_clips":len(motions),
   "native_skeletal_npcs_spawned":0,
   "npc_skeletal_playback_gpu_verified":False}
 AUDIT.parent.mkdir(parents=True,exist_ok=True)
 AUDIT.write_text(json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
 return report
if __name__=="__main__":
 r=run();print(json.dumps(r,indent=2,ensure_ascii=False))

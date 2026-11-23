#!/usr/bin/env python3
"""Cook exact original UE ActionRPG BT_NPC, BT_Boss, BT_Player and BB_Base.

Source metadata only: real C++/Blueprint task executions, EQS/Recast,
decorator/observer modes and service tick policies are NOT inferred.
"""
from __future__ import annotations
import hashlib,json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
ORIGINAL=ROOT.parent/"Projects/ActionRPG_UE5-main/Content"
P=ROOT.parent/"Projects/ActionRPG_NorthStar"
SRC=P/"migration/original_ai_tree_graphs.json"
OUT=P/"assets/data/actionrpg_original_behavior_trees.json"
REPORT=P/"migration/behavior_tree_source_cook_report.json"
COUNTS={"Blueprints/AI/GruntAI/BT_NPC":31,
        "Blueprints/AI/BossAI/BT_Boss":20,
        "Blueprints/AI/PlayerAI/BT_Player":27}
KEYS={
 "TargetToFollow":"Object",
 "DistToTarget":"Float",
 "IsAttacking":"Bool",
 "SelfActor":"Object",
 "isRanged":"Bool",
 "MoveToLocation":"Vector",
 "CanSeePlayer":"Bool"
}
def nodes(root):
 if not root:return []
 result=[root]
 for group in ("services","decorators"):
  for child in root.get(group,[]):result.extend(nodes(child))
 for branch in root.get("children",[]):
  for kind in ("child_composite","child_task"):result.extend(nodes(branch.get(kind)))
  for child in branch.get("decorators",[]):result.extend(nodes(child))
 return result
def run():
 data=json.loads(SRC.read_text("utf8"))
 if data.get("schema")!="northstar.actionrpg.source_bt_readonly.v1":
  raise ValueError("Original Unreal read-only behavior source unavailable")
 graph={};names={}
 for rel,n in COUNTS.items():
  row=data["trees"][rel]
  source=ORIGINAL/(rel+".uasset")
  if row["source_sha256"]!=hashlib.sha256(source.read_bytes()).hexdigest():
   raise ValueError("Original UE BehaviorTree modified: "+rel)
  if row.get("status")!="loaded":raise ValueError("Original UE BT graph not loaded: "+rel)
  tree=nodes(row["root"])
  if len(tree)!=n:raise ValueError("Original UE BT node cardinality changed: "+rel)
  if any(x.get("recursive") for x in tree):raise ValueError("Incomplete UE graph recursion")
  graph[Path(rel).name]={"source":row["source"],"sha256":row["source_sha256"],
       "node_count":len(tree),"blackboard":row["blackboard_asset"],
       "root":row["root"],"task_types":sorted({
           x.get("class","") for x in tree if x.get("class","").startswith("BTTask")})}
  names[Path(rel).name]=sorted({x.get("class","") for x in tree})
 bb=data["blackboard"]
 src=ORIGINAL/"Blueprints/AI/BB_Base.uasset"
 if bb["source_sha256"]!=hashlib.sha256(src.read_bytes()).hexdigest():
  raise ValueError("Original UE Blackboard asset modified")
 exported={}
 for item in bb["keys"]:
  name=item["entry_name"]
  type_name=item["key_type"].split(":")[-1]
  expected=KEYS.get(name)
  if expected is None or not type_name.startswith("BlackboardKeyType_"+expected+"_"):
   raise ValueError("Missing/wrong original Blackboard entry: "+str(item))
  if name in exported:raise ValueError("Duplicate source Blackboard key")
  exported[name]=expected
 if exported!=KEYS:raise ValueError("Expected 7 exact original Blackboard keys")
 catalog={"schema":"northstar.actionrpg.original_behavior_trees.v1",
 "source_native_unreal_graphs":3,"source_native_unreal_nodes":sum(COUNTS.values()),
 "source_blackboard_keys":exported,
 "source_graph_structure_preserved":True,
 "blueprint_task_execution_parity":False,
 "native_recast_navmesh_parity":False,
 "native_eqs_parity":False,
 "trees":graph}
 OUT.write_text(json.dumps(catalog,ensure_ascii=False,indent=2)+"\n","utf8")
 REPORT.write_text(json.dumps({"source_nodes":sum(COUNTS.values()),
 "source_trees":list(COUNTS),
 "blackboard_keys":KEYS,
 "tasks_by_tree":{n:sorted(t["task_types"])for n,t in graph.items()},
 "not_yet_implemented":["Custom Blueprint BT task and service bodies",
 "Original BT decorator abort semantics, tick services and subtree expansion",
 "UE Recast navigation and EQS obstacle sampling"]},ensure_ascii=False,indent=2)+"\n","utf8")
 print(json.dumps({"trees":len(graph),"nodes":sum(COUNTS.values()),
      "blackboard_keys":len(exported),"asset":str(OUT)},ensure_ascii=False))
if __name__=="__main__":run()

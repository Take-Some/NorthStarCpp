#!/usr/bin/env python3
"""Source-grounded ActionRPG Unreal material graph coverage, no invented edges."""
import json,collections,hashlib
from pathlib import Path
M=Path(__file__).resolve().parents[1].parent/"Projects/ActionRPG_NorthStar/migration"
raw=(M/"original_material_expression_dags.json").read_bytes()
src=json.loads(raw)
assert src["source_count"]==60 and len(src["rows"])==60
all_types=collections.Counter()
connected=0
outputs=collections.Counter()
unsupported=collections.Counter()
preview=[]
native_ops=set("Constant Constant2Vector Constant3Vector Constant4Vector ScalarParameter VectorParameter TextureSample TextureSampleParameter2D Multiply Add Subtract Divide Power LinearInterpolate OneMinus Saturate Clamp Sine ComponentMask TextureCoordinate Reroute".split())
for row in src["rows"]:
 assert row["status"]=="exported"
 graph={n["id"]:n for n in row["nodes"]}
 assert len(graph)==len(row["nodes"])
 all_types.update(n["type"].removeprefix("MaterialExpression")for n in row["nodes"])
 for n in row["nodes"]:
  assert len(n.get("input_nodes",[]))==len(n.get("input_names",[])),(row["package"],n["id"])
  for input_id in n.get("input_nodes",[]):
   if input_id:
    connected+=1
    assert input_id in graph,(row["package"],n["id"],input_id)
 for port,ref in row["roots"].items():
  if not ref or "_error" in port:continue
  outputs[port]+=1
  assert ref in graph,(row["package"],port,ref)
  seen=set();stack=[ref];branch=collections.Counter()
  while stack:
   item=stack.pop()
   if item in seen:continue
   seen.add(item)
   node=graph[item];kind=node["type"].removeprefix("MaterialExpression")
   branch[kind]+=1
   if kind not in native_ops:unsupported[kind]+=1
   stack.extend(x for x in node.get("input_nodes",[])if x)
  preview.append({"source":row["package"],"terminal":port,
      "source_nodes":len(seen),"operations":dict(branch),
      "fully_supported_operator_types":all(x in native_ops for x in branch)})
out={"schema":"northstar.actionrpg.material_dag_coverage.v1",
 "original_source_materials":60,"original_expressions":sum(all_types.values()),
 "source_connected_edges":connected,"source_root_output_bindings":dict(outputs),
 "original_expression_type_histogram":dict(all_types),
 "unsupported_reachable_operation_occurrences":dict(unsupported),
 "branches":preview,"full_gpu_1_to_1":False,
 "source_dag_sha256":hashlib.sha256(raw).hexdigest()}
(M/"ORIGINAL_MATERIAL_GRAPH_COVERAGE.json").write_text(json.dumps(out,ensure_ascii=False,indent=2)+"\n","utf8")
print("PASS material DAG",out["original_source_materials"],"masters",out["original_expressions"],
 "nodes",connected,"edges",sum(outputs.values()),"output roots")

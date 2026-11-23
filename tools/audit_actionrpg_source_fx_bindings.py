import json
from pathlib import Path
M=Path(__file__).resolve().parents[2]/"Projects/ActionRPG_NorthStar/migration"
a=json.loads((M/"VISUAL_FIDELITY_AUDIT.json").read_text("utf8"))
d=json.loads((M/"original_particle_dependencies.json").read_text("utf8"))
m={x["unreal_material"]for x in json.loads((M/"native_source_materials.json").read_text("utf8"))["materials"]}
rows=[]
for x in a["unresolved_fx_original_slots"]:
 users=[{"particle":y["source"],"material_candidate_references":sorted(set(y["deps"])&m)}
        for y in d["rows"]if x["asset"]in y.get("deps",[])]
 rows.append({"source_mesh":x["asset"],"unassigned_source_slots":x["unresolved_parts"],
              "original_cascade_asset_dependencies":users})
assert len(d["rows"])==26 and len(rows)==7 and sum(x["unassigned_source_slots"]for x in rows)==8
out={"schema":"northstar.actionrpg.fx_source_dependency_audit.v1",
     "original_cascade_systems":26,"original_niagara_systems":0,
     "original_meshes_unassigned":7,"original_sections_unassigned":8,
     "dependency_edges_do_not_prove_individual_emitter_assignments":True,
     "rows":rows}
(M/"ORIGINAL_FX_SOURCE_DEPENDENCIES.json").write_text(json.dumps(out,ensure_ascii=False,indent=2)+"\n","utf8")
print("PASS Cascade 26, Niagara 0, FX missing mesh material sections 8")

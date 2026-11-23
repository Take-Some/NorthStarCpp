#!/usr/bin/env python3
"""Audit additional original direct XBM maps for recovered RED4 meshes."""
from pathlib import Path
from collections import Counter
import json,sys
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.expand_cp77_material_textures import read_mesh,slot_map,role
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
scene=json.loads((PROJECT/"official_benchmark_manifest.json").read_text(encoding="utf8"))
bindings=json.loads((PROJECT/"cp77_additional_material_manifest.json").read_text(encoding="utf8"))
available=set(bindings["source_texture_map"])
existing=set(bindings["bindings"])
weights=Counter(p["mesh"] for p in scene["placements"])
textures=Counter()
slots=Counter()
processed=0
for ref in scene["assets"]:
    raw=PROJECT/"cp77_missing_raw"/Path(ref).with_suffix(".mesh.json")
    if not raw.is_file():continue
    doc=read_mesh(ref)
    if doc is None:continue
    processed+=1
    for slot,paths in slot_map(doc).items():
        key=ref+"|"+slot
        for path in paths:
            if not role(path) or path in available:continue
            textures[path]+=weights[ref]
            slots[key]+=weights[ref]
result={
    "schema":"northstar.cp77.recovered-direct-textures.v1",
    "recovered_meshes_with_source_json":processed,
    "new_direct_xbm_references":len(textures),
    "affected_material_slots":len(slots),
    "top_original_xbm":textures.most_common(120),
    "top_source_slots":slots.most_common(60),
    "warning":"Only exact direct XBM paths, not missing external MI or multilayer stacks",
}
out=ROOT/"out/qa/cp77_opt_round7/recovered_direct_xbm_audit.json"
out.write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
print(json.dumps({k:v for k,v in result.items() if not k.startswith("top_")},ensure_ascii=False,indent=2))

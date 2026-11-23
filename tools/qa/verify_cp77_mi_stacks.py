#!/usr/bin/env python3
"""Check source RED4 MI multilayer readiness without modifying native assets."""
from pathlib import Path
import collections,json,sys
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.dev.cp77_full_multilayer_materials import load_setup,source_layer,mask_files
from tools.expand_cp77_material_textures import alias
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
slots=json.loads((PROJECT/"cp77_mi_multilayer_source_slots.json").read_text(encoding="utf8"))["slots"]
j=json.loads((PROJECT/"cp77_additional_material_manifest.json").read_text(encoding="utf8"))
texmap={ref:value["native_ref"] for ref,value in j["source_texture_map"].items()}
for ref in json.loads((ROOT/"out/qa/cp77_opt_round6/mi_multilayer_source/missing_template_xbm.json").read_text(encoding="utf8")):
    texmap[ref]="textures/new_source@"+alias(ref)
errors=collections.Counter()
ready=0
for key,info in slots.items():
    try:
        layers=load_setup(info["setup"])["layers"]
        masks=mask_files(info["mask"])
        if len(masks)<len(layers):raise ValueError("missing original mask slices")
        for layer in layers:
            mapped,reason=source_layer(layer,texmap)
            if mapped is None:raise ValueError(reason)
        ready+=1
    except (ValueError,KeyError,OSError) as ex:
        errors[str(ex)]+=1
print(json.dumps({"ready":ready,"total":len(slots),"failures":dict(errors)},ensure_ascii=False,indent=2))
if errors:sys.exit(1)

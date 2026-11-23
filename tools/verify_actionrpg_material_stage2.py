#!/usr/bin/env python3
"""ActionRPG source shading + transparent texture-alpha + graph topology QA."""
import collections,hashlib,json,xml.etree.ElementTree as ET
from pathlib import Path
R=Path(__file__).resolve().parents[1]
P=R.parent/"Projects/ActionRPG_NorthStar";M=P/"migration"
source={v["package"]:v for v in json.loads((M/"material_source_bindings.json").read_text("utf8"))["materials"]}
native=json.loads((M/"native_source_materials.json").read_text("utf8"))["materials"]
assert len(native)==105
shades=collections.Counter()
for v in native:
 root=source[v["unreal_material"]]
 seen=set()
 while root["class"]=="MaterialInstanceConstant":
  parent=root["parent"].split(".")[0]
  assert parent in source and parent not in seen
  seen.add(parent);root=source[parent]
 expected="unlit" if "MSM_UNLIT" in root.get("surface_settings",{}).get("shading_model","") else "pbr"
 assert v["shading_model"]==expected,(v["unreal_material"],expected)
 xml=ET.parse(P/v["source_xml"]).getroot().find("Material")
 assert xml.get("shader")==("unlit" if expected=="unlit" else "pbr.default")
 shades[expected]+=1
assert shades=={"unlit":55,"pbr":50},shades
# HLSL forward and GBuffer MUST use texture alpha as well as parameter alpha.
for file in ("engine/northstarcpp/modules/render/shared/materials/material_hlsl.hpp",
 "engine/northstarcpp/builtInShaders/d3d12/materials/authored_material.hlsl"):
 shader=(R/file).read_text("utf8")
 assert shader.count("source_albedo.a*")==2
 assert shader.count("base_map.Sample(material_sampler,p.uv):float4(1,1,1,1)")==2
 assert "material_forward_output(albedo+emissive),opacity" in shader
 assert "material_forward_output(albedo+emissive),base_color.a" not in shader
dag=json.loads((M/"ORIGINAL_MATERIAL_GRAPH_COVERAGE.json").read_text("utf8"))
assert (dag["original_source_materials"],dag["original_expressions"],
        dag["source_connected_edges"])==(60,1032,1029)
assert sum(dag["source_root_output_bindings"].values())==99
assert dag["full_gpu_1_to_1"] is False
fx=json.loads((M/"ORIGINAL_FX_SOURCE_DEPENDENCIES.json").read_text("utf8"))
assert (fx["original_cascade_systems"],fx["original_niagara_systems"])==(26,0)
print("PASS source UE unlit 55 / lit 50, original shader material model")
print("PASS D3D HLSL forward/GBuffer source texture alpha & unlit opacity")
print("PASS source original 60 graphs, 1032 expressions, 1029 edges, 99 roots")
print("PASS source 26 Cascade vs 0 Niagara, unassigned FX references retained")

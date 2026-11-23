#!/usr/bin/env python3
"""Unreal original blend inheritance + YMAT/engine source regression."""
import collections,hashlib,json,sys,xml.etree.ElementTree as ET
from pathlib import Path
R=Path(__file__).resolve().parents[1]
P=R.parent/"Projects"/"ActionRPG_NorthStar";M=P/"migration"
source={x["package"]:x for x in json.loads((M/"material_source_bindings.json").read_text("utf8"))["materials"]}
materials=json.loads((M/"native_source_materials.json").read_text("utf8"))["materials"]
expected=collections.Counter()
for m in materials:
 origin=source[m["unreal_material"]];visited=set()
 while origin.get("class")=="MaterialInstanceConstant":
  parent=origin.get("parent","").split(".")[0]
  assert parent not in visited and parent in source,(m["unreal_material"],parent)
  visited.add(parent);origin=source[parent]
 mode=origin.get("surface_settings",{}).get("blend_mode","")
 resolved=next((v for key,v in (
   ("BLEND_ADDITIVE","additive"),("BLEND_MODULATE","modulate"),
   ("BLEND_MASKED","masked"),("BLEND_TRANSLUCENT","translucent"))
   if key in mode),"opaque")
 assert m["blend"]==resolved,(m["unreal_material"],m["blend"],resolved)
 root=ET.parse(P/m["source_xml"]).getroot()
 mat=root.find("Material")
 assert mat.get("name")==m["native_reference"].split("@")[-1]
 assert mat.find("Surface").get("blend")==resolved
 native=P/"assets"/m["native_reference"].split("@")[0]
 assert hashlib.sha256(native.read_bytes()).hexdigest()==m["native_sha256"]
 expected[resolved]+=1
assert expected=={"opaque":31,"masked":13,"translucent":31,"additive":29,"modulate":1},expected
print("PASS original Unreal master-material inheritance 105/105")
print("PASS original YMAT source blend XML/NEF8 SHA 105/105")
print("PASS 29 additive, 1 modulate, 31 translucent, 13 masked, 31 opaque")

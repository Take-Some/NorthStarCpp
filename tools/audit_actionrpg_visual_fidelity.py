#!/usr/bin/env python3
"""Complete read-only visual-asset audit of source ActionRPG versus NorthStar.

Ground truth: UE5.8 content-only Material/StaticMesh/SkeletalMesh/Texture2D
source metadata + Unreal TextureExporterPNG pixel payloads + original LOD0
glTF from UE AssetExportTask. Audit native NETD, YDR, YDD and YMAT bindings.
No claims of pixel-renderer/shader graph parity.
"""
from pathlib import Path
import hashlib,json,struct,zlib,math,collections,sys,xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from blake3 import blake3
from tools.cook_actionrpg_static_meshes import glb_geometry
from tools.rebind_actionrpg_materials import split_sections
from tools.dev.cp77_glb_parts_to_ydr import verify_parts
P=ROOT.parent/"Projects"/"ActionRPG_NorthStar"
M=P/"migration";A=P/"assets"
def load(file):return json.loads((M/file).read_text("utf8"))
source=load("ue_visual_fidelity_source.json")
texture_export=load("ue_original_texture_export.json")["files"]
embedded=load("embedded_media_report.json")["files"]
upgraded=load("visual_fidelity_texture_upgrade.json")["textures"]
source_mats=load("material_source_bindings.json")["materials"]
native_mats=load("native_source_materials.json")["materials"]
original_static={x["source"]:x for x in source["assets"]if x["class"]=="StaticMesh"}
original_skel={x["source"]:x for x in source["assets"]if x["class"]=="SkeletalMesh"}
errors=[];warnings=[]
texture_stats={"original_ue_textures":len(texture_export),
 "original_png_exported":0,"ytd_nef8_verified":0,
 "color_spaces_verified":0,"original_export_dimensions_verified":0,
 "embedded_png_different_dimensions":0,
 "original_source_ytd_recooked":sum(x["changed"]for x in upgraded.values())}
for name,texture in sorted(texture_export.items()):
 old=embedded[name.removeprefix("/Game/")+".uasset"]
 asset=A/old["native_path"]
 if not asset.is_file():errors.append("missing YTD "+str(asset));continue
 blob=asset.read_bytes()
 if hashlib.sha256(blob).hexdigest()!=old["native_sha256"]:
  errors.append("stale YTD SHA "+str(asset));continue
 if blob[:4]!=b"NEF8":errors.append("invalid YTD NEF8 "+str(asset));continue
 raw=zlib.decompress(blob[128:],-15)
 if blake3(raw).digest()!=blob[64:96] or raw[:4]!=b"NETD":
  errors.append("invalid YTD decoded payload "+str(asset));continue
 # NETD index section 64, first entry at 128; verify exact color-space.
 v=struct.unpack_from("<QQQIHHIIIII",raw,128)
 width,height,colorspace=v[6],v[7],v[10]
 expected=(texture["export_width"],texture["export_height"],
           2 if texture["source_srgb"]=="True" else 1)
 if (width,height,colorspace)!=expected:
  errors.append("YTD pixel dimensions/space disagree with Unreal "+name)
 else:
  texture_stats["original_export_dimensions_verified"]+=1
  texture_stats["color_spaces_verified"]+=1
 if (old["width"],old["height"])!=(width,height):
  texture_stats["embedded_png_different_dimensions"]+=1
 png=M/texture["path"]
 if not png.is_file() or hashlib.sha256(png.read_bytes()).hexdigest()!=texture["png_sha256"]:
  errors.append("Unreal source PNG changed "+name)
 else:texture_stats["original_png_exported"]+=1
 texture_stats["ytd_nef8_verified"]+=1
static=load("native_static_meshes.json")["models"]
rebound=load("rebound_static_materials.json")["models"]
static_stats={"source_unreal_static_meshes":len(original_static),
 "native_static_models":0,"source_geometry_triangles":0,
 "original_native_vertices_compared":0,
 "original_uv_channels_compared":0,
 "original_vertex_attribute_mismatches":0,
 "original_sections_verified":0,"native_import_unresolved_sections":0,
 "unassigned_original_source_slots":0,
 "native_variants":0}
for relative,meta in sorted(static.items()):
 package="/Game/"+str(Path(relative).with_suffix("")).replace("\\","/")
 if package not in original_static:errors.append("Missing UE StaticMesh "+package);continue
 record=rebound.get(package)
 if not record or record.get("status")!="native_materials_rebound":
  errors.append("Native YDR rebind absent "+package);continue
 original_slots=original_static[package]["slots"]
 static_stats["unassigned_original_source_slots"]+=sum(not x["material"]for x in original_slots)
 # This project now cooks directly from independent UE GeometryScript
 # source LOD0. The former FBX/glTF reference is NOT ground truth and
 # contains the large stretched triangles found in the screenshot.
 from tools.cook_actionrpg_static_geometry_direct import decode,cook_sections,checked_geometry
 direct=next((r for r in load("direct_static_geometry_export_report.json")["rows"]
             if r["source"]==package),None)
 if not direct:errors.append("Direct Unreal GeometryScript source export missing "+package);continue
 original=decode(direct)
 parts=cook_sections(original)
 independent=next((r for r in load("ue_independent_static_geom_audit.json")["rows"]
                   if r["name"]==package),None)
 if not independent:errors.append("Independent Unreal LOD0 validation missing "+package);continue
 try:checked_geometry(independent,parts)
 except Exception as exc:
  errors.append("Direct source LOD0 geometry fidelity mismatch "+package+": "+str(exc))
 refs=record["source_ymat_bindings"]
 if len(refs)!=len(parts):
  errors.append("Direct UE StaticMesh section mismatch "+package);continue
 ydr=A/record["native_mesh"]
 verify_parts(ydr,refs)
 native=zlib.decompress(ydr.read_bytes()[128:],-15)
 strings_start,strings_size,geo_start=struct.unpack_from("<QQQ",native,16)
 offset=geo_start+72
 for part,ref in zip(parts,refs):
  _,_,nv,ni=struct.unpack_from("<4I",native,offset)
  if (nv,ni)!=(len(part["vertices"]),len(part["indices"])):
   errors.append("Direct source LOD0 vertex/index mismatch "+package);break
  at=offset+52
  for i,original_vertex in enumerate(part["vertices"]):
   actual=struct.unpack_from("<8f",native,at+i*80)
   if any(not math.isclose(a,b,rel_tol=1e-6,abs_tol=2e-5)
          for a,b in zip(actual,original_vertex)):
    static_stats["original_vertex_attribute_mismatches"]+=1
    if len(errors)<30:errors.append("Direct UE LOD0 position/normal/UV discrepancy "+package)
   static_stats["original_native_vertices_compared"]+=1
   static_stats["original_uv_channels_compared"]+=1
  offset+=52+80*nv+4*ni
  static_stats["original_sections_verified"]+=1
 static_stats["source_geometry_triangles"]+=original["num_triangles"]
 static_stats["native_import_unresolved_sections"]+=record["unresolved_parts"]
 static_stats["native_static_models"]+=1
 for variation in record.get("source_variations",[]):
  path=A/variation["variant_native_mesh"]
  if not path.is_file():errors.append("Missing material variant "+str(path))
  elif path!=ydr:
   static_stats["native_variants"]+=1
   if path.read_bytes()[:4]!=b"NEF8":errors.append("Invalid YDR variant "+str(path))
skinned=load("original_skinned_cook_report.json")
skel_stats={"unreal_source_skeletal_meshes":len(original_skel),
 "source_native_ydd":0,"original_skeletal_triangles":0,
 "verified_source_material_slots":0,
 "native_ydd_hash_verified":0}
for item in skinned["meshes"]:
 source_name=item["source"]
 if source_name not in original_skel:
  errors.append("Missing original UE skeletal source "+source_name);continue
 slots=original_skel[source_name]["slots"]
 if len(slots)!=item["source_material_slots"]:
  errors.append("Skeletal source slot mismatch "+source_name)
 else:skel_stats["verified_source_material_slots"]+=len(slots)
 if any(not x["material"] for x in slots):
  warnings.append("Original UE skeletal slot has no assigned Material "+source_name)
 dest=A/item["model"]
 if not dest.is_file():errors.append("Missing original YDD "+source_name);continue
 if hashlib.sha256(dest.read_bytes()).hexdigest()!=item["cooked_sha256"]:
  errors.append("Original YDD hash mismatch "+source_name)
 else:skel_stats["native_ydd_hash_verified"]+=1
 if item["source_triangles"]!=item["native_triangles"]:
  errors.append("Original skinned triangle count changed "+source_name)
 skel_stats["source_native_ydd"]+=1
 skel_stats["original_skeletal_triangles"]+=item["source_triangles"]
material_stats={"original_ue_materials":len(source_mats),
 "northstar_source_materials":len(native_mats),
 "original_render_graphs_executed_1_to_1":0,
 "ymat_binary_present":0,"source_material_xml_present":0,
 "source_texture_slot_references":0,"missing_ytd_dependencies":0,
 "materials_with_no_base_color":0,"masked_source_materials":0,
 "source_graph_role_repaired":0,
 "source_ymat_changed_by_repair_backups":0,
 "additional_heuristic_ymat":len(load("derived_materials_report.json")["materials"]),
 "unresolved_native_import_sections":static_stats["native_import_unresolved_sections"]}
# Unreal source blend modes are shader-level semantics, not just texture maps.
material_stats["source_master_blend_modes"]=dict(collections.Counter(
    x.get("surface_settings",{}).get("blend_mode","unknown")
    for x in source_mats if x["class"]=="Material"))
material_stats["native_source_blend_modes"]=dict(collections.Counter(m["blend"] for m in native_mats))
material_stats["gpu_additive_modulate_blending_impl"]=True
material_stats["unreal_additive_shader_graphs_reimplemented"]=False
material_stats["unreal_modulate_shader_graphs_reimplemented"]=False
raw_source_by_name={x["package"]:x for x in source_mats}
for item in native_mats:
 package=item["unreal_material"]
 if package not in raw_source_by_name:errors.append("YMAT has no source "+package)
 ref=item["native_reference"].split("@",1)[0]
 dest=A/ref
 if not dest.is_file():errors.append("Missing source YMATERIAL "+str(dest))
 elif hashlib.sha256(dest.read_bytes()).hexdigest()!=item["native_sha256"]:
  errors.append("Native YMAT hash mismatches report "+package)
 else:material_stats["ymat_binary_present"]+=1
 xml=P/item["source_xml"]
 if not xml.is_file():errors.append("Missing source YMAT XML "+package)
 else:
  try:
   root=ET.parse(xml).getroot()
   for node in root.findall(".//Texture"):
    resource=node.attrib.get("ref","")
    if resource.startswith("textures/"):
     material_stats["source_texture_slot_references"]+=1
     file=A/resource.split("@",1)[0]
     if not file.is_file():
      material_stats["missing_ytd_dependencies"]+=1
      errors.append("Missing YTD dependency "+package+": "+resource)
   material_stats["source_material_xml_present"]+=1
  except Exception as exc:errors.append("Invalid generated source XML "+package+" "+str(exc))
 if item.get("base_color") is None:material_stats["materials_with_no_base_color"]+=1
 if item.get("blend")=="masked":material_stats["masked_source_materials"]+=1
role_backups=M/"backups_before_graph_role_repair"
material_stats["source_ymat_changed_by_repair_backups"]=sum(
  f.suffix==".ymat"for f in role_backups.rglob("*")if f.is_file())
# Heuristic materials are deliberately NOT claimed equivalent to UE graphs,
# but still require valid native dictionaries, dependencies and source XML.
from tools.asset_pipeline import material_names
derived=load("derived_materials_report.json")["materials"]
material_stats["derived_ymat_binary_verified"]=0
material_stats["derived_ymat_xml_verified"]=0
material_stats["derived_ymat_source_texture_references"]=0
for item in derived:
 path=A/item["native_path"].split("@",1)[0]
 if not path.is_file():
  errors.append("Missing derived YMAT "+str(path));continue
 if hashlib.sha256(path.read_bytes()).hexdigest()!=item["native_sha256"]:
  errors.append("Derived YMAT checksum mismatch "+str(path));continue
 name=item["native_path"].split("@",1)[-1]
 if name not in material_names(path):
  errors.append("Derived YMAT named material absent "+str(path));continue
 material_stats["derived_ymat_binary_verified"]+=1
 xml=P/item["source_xml"]
 if not xml.is_file():errors.append("Missing derived original XML "+str(xml));continue
 try:
  x=ET.parse(xml).getroot()
  for node in x.findall(".//Texture"):
   ref=node.attrib.get("ref","")
   if ref.startswith("textures/"):
    material_stats["derived_ymat_source_texture_references"]+=1
    if not (A/ref.split("@",1)[0]).is_file():
     errors.append("Missing derived YTD texture "+ref)
  material_stats["derived_ymat_xml_verified"]+=1
 except Exception as exc:errors.append("Malformed derived XML "+str(exc))
# The fallback diagnostic material is only used when UE's own source mesh
# material slot is empty or is /Engine/WorldGridMaterial.
fallback=A/"materials/unreal/import_unresolved.ymat"
material_stats["diagnostic_fallback_ymat_present"]=fallback.is_file()
if not fallback.is_file() or "unresolved" not in material_names(fallback):
 errors.append("Original unassigned-slot diagnostic YMAT missing")
scene=load("native_worlds/ActionRPG_P_NorthStar.json")
scene_stats={"source_original_static_instances":scene["native_mesh_instances"],
 "native_static_instance_references_verified":0,
 "missing_scene_meshes":0,"source_material_identity_reported":0}
for x in scene["native_mesh_entries"]:
 path=A/x["native_asset"]
 if path.is_file():scene_stats["native_static_instance_references_verified"]+=1
 else:
  scene_stats["missing_scene_meshes"]+=1
  errors.append("Missing native scene YDR "+x["native_asset"])
 if x.get("source_materials"):scene_stats["source_material_identity_reported"]+=1
scene_material_refs=collections.Counter(
    m.split(".",1)[0] for entry in scene["native_mesh_entries"]
    for m in entry.get("source_materials",[]))
source_material_index={m["unreal_material"]:m for m in native_mats}
scene_stats["unique_unreal_material_assignments"]=len(scene_material_refs)
scene_stats["source_scene_materials_with_no_texture_base"]=[
  {"material":name,"instances":count}
  for name,count in scene_material_refs.items()
  if name in source_material_index and not source_material_index[name].get("base_color")]
if len(scene["native_mesh_entries"])!=scene["native_mesh_instances"]:
 errors.append("Native Scene mesh instances != source scene manifest")
fx_unknown=[{"asset":asset,"native_parts":row["lod0_parts"],
             "unresolved_parts":row["unresolved_parts"],
             "original_ue_source_materials":original_static.get(asset,{}).get("slots",[])}
 for asset,row in rebound.items()if row["unresolved_parts"]]
for row in fx_unknown:
 if row["original_ue_source_materials"] and all(
      not slot["material"]or slot["material"].startswith("/Engine/")
      for slot in row["original_ue_source_materials"]):
  row["source_reason"]="Unreal original missing Material or /Engine fallback; cannot infer exact game material"
 else:errors.append("Unexpected missing material from source model "+row["asset"])
warnings.extend([
 "Native source YMATs remain reduced PBR approximations; Unreal material node graph/UV animation/vertex masks not implemented",
 "Original Unreal 1:1 Material Graph, special translucent/additive shaders, Niagara FX and pixel screenshot parity not established",
 "Original empty Material references for selected FX meshes cannot be mapped to exact game YMAT without source assignment",
 "Static UV/source vertex audit uses original Unreal GeometryScript LOD0, not a GPU screenshot",
 "Source TextureExporterPNG pixels are exported without original runtime GPU block-compression/mip filtering parity guarantees"
])
result={
 "schema":"northstar.actionrpg.visual_fidelity_audit.v1",
 "source":"vahabahmadvand/ActionRPG_UE5, original local source packages, read-only UE 5.8 isolated copy",
 "textures":texture_stats,
 "static_models":static_stats,
 "skeletal_models":skel_stats,
 "materials":material_stats,
 "scene":scene_stats,
 "unresolved_fx_original_slots":fx_unknown,
 "error_count":len(errors),
 "errors":errors,
 "warnings":warnings,
 "full_unreal_material_graph_parity":False,
 "gpu_screenshot_pixel_parity_verified":False,
 "original_texture_source_png_and_native_ytd_verified":(
   texture_stats["ytd_nef8_verified"]==194 and
   texture_stats["original_export_dimensions_verified"]==194 and
   texture_stats["color_spaces_verified"]==194),
 "native_source_texture_provenance":"Unreal TextureExporterPNG, NOT embedded uasset preview PNG"
}
out=M/"VISUAL_FIDELITY_AUDIT.json"
out.write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
print(json.dumps({key:value for key,value in result.items()
                  if key not in ("unresolved_fx_original_slots","errors","warnings")},
                 ensure_ascii=False,indent=2))
if errors:
 for error in errors[:25]:print("ERROR:",error)
 sys.exit(1)

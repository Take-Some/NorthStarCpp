#!/usr/bin/env python3
"""Extract and bind directly referenced RED4 XBM textures to native YMAT submeshes.

This pass does NOT attempt to flatten RED4 multilayer .mlsetup/.mlmask/.mi
graphs. It binds original, directly referenced XBM resources only, retaining
a provenance manifest of every deliberately unresolved dependency.
"""
from __future__ import annotations
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import sys
import tempfile
import xml.etree.ElementTree as ET
import zlib
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.dev.pack_png_native_ytd import pack_ytd,longpath
from tools.pack_native_ymat import build_ymat
import tools.create_cp77_official_benchmark as official
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
RAW=(PROJECT/"cp77_bench_raw",PROJECT/"cp77_instanced_additional_raw",
     PROJECT/"cp77_actor_mesh_raw",PROJECT/"benchmark_elcoyote_raw",
     PROJECT/"cp77_missing_raw")
XBM_RAW=PROJECT/"cp77_additional_textures_raw"
PNG=PROJECT/"cp77_additional_textures_png"
SELECT=PROJECT/"cp77_additional_texture_selection.json"
MANIFEST=PROJECT/"cp77_additional_material_manifest.json"
CHUNK_SIZE=13
MAX_EXTRA_TEXTURES=45
SKIP=('\\editor\\','\\placeholder\\','\\ink\\','\\fx\\_textures\\','\\small_white','\\small_flat_normal','\\white.xbm','\\black.xbm')

def read_mesh(ref):
    for raw in RAW:
        p=raw/Path(ref).with_suffix(".mesh.json")
        if p.exists():return json.loads(p.read_text(encoding="utf-8"))["Data"]["RootChunk"]
    return None

def src_path(value):
    if isinstance(value,dict):
        x=value.get("DepotPath")
        if isinstance(x,dict):
            v=x.get("$value")
            if isinstance(v,str):return v.replace("/","\\")
    return None

def xbm_paths(value):
    found=[]
    def visit(v):
        if isinstance(v,dict):
            x=src_path(v)
            if x and x.lower().endswith(".xbm"):
                found.append(x)
                return
            for vv in v.values():visit(vv)
        elif isinstance(v,list):
            for vv in v:visit(vv)
    visit(value)
    return list(dict.fromkeys(found))

def slot_map(doc):
    entries=doc.get("materialEntries",[])
    mats=doc.get("localMaterialBuffer",{}).get("materials",[])
    result={}
    for item in entries:
        if not item.get("isLocalInstance",False):continue
        idx=int(item.get("index",-1))
        name=item.get("name",{}).get("$value")
        if not isinstance(name,str) or not 0<=idx<len(mats):continue
        mat=mats[idx]
        refs=xbm_paths(mat.get("values",[]))
        if refs:result[name]=refs
    return result

def role(p):
    stem=Path(p).stem.lower()
    if re.search(r"(_n|_normal|normalmap)$",stem):return "normal"
    if re.search(r"(_r|_rough|roughness)$",stem):return "roughness"
    if re.search(r"(_e|_emissive|_glow)$",stem):return "emissive"
    if re.search(r"(_d|_diffuse|_albedo|_color|_basecolor)$",stem):return "base_color"
    return None

PRIMARY_TEXTURE_PARAMETERS = {
    "BaseColor": "base_color",
    "Albedo": "base_color",
    "DiffuseTexture": "base_color",
    "Normal": "normal",
    "NormalTexture": "normal",
}


def authored_primary_maps(material):
    candidates = {}
    for value in material.get("values", []):
        for parameter, resource in value.items():
            slot = PRIMARY_TEXTURE_PARAMETERS.get(parameter)
            path = src_path(resource)
            if slot and path and path.lower().endswith(".xbm"):
                candidates.setdefault(slot, set()).add(path.casefold())
    # Ambiguous inputs may be part of a custom shader. Preserve its existing
    # mapping until the importer can model the shader's parameter semantics.
    return {slot: next(iter(paths)) for slot, paths in candidates.items()
            if len(paths) == 1}


def use_authored_primary_maps(materials, available):
    packed = {path.casefold(): native for path, native in available.items()}
    local_by_mesh = {}
    changes = {}
    for config in materials.values():
        mesh = config["source_ref"]
        if mesh not in local_by_mesh:
            doc = read_mesh(mesh) or {}
            local = doc.get("localMaterialBuffer", {}).get("materials", [])
            local_by_mesh[mesh] = {
                entry["name"]["$value"]: local[entry["index"]]
                for entry in doc.get("materialEntries", [])
                if entry.get("isLocalInstance") and 0 <= entry["index"] < len(local)
            }
        source = local_by_mesh[mesh].get(config["source_slot"])
        if source is None:
            continue
        maps = config["maps"]
        for slot, path in authored_primary_maps(source).items():
            native = packed.get(path)
            if native and maps.get(slot) != native:
                maps[slot] = native
                changes.setdefault(config["material"], {})[slot] = native
    return changes


def refresh_primary_bindings():
    """Correct installed YMAT references using the existing native YTD entries."""
    manifest = json.loads(MANIFEST.read_text(encoding="utf8"))
    available = {path: info["native_ref"]
                 for path, info in manifest["source_texture_map"].items()}
    changes = use_authored_primary_maps(manifest["bindings"], available)
    if not changes:
        return {"materials_updated": 0, "texture_slots_updated": 0}

    library = PROJECT / "assets/materials/cp77_official.ymat.xml"
    native_library = library.with_suffix("")
    original_xml = library.read_bytes()
    original_native = native_library.read_bytes()
    if zlib.decompress(original_native[128:], -15) != original_xml:
        raise ValueError("Installed native YMAT and authoring XML differ")
    root = ET.fromstring(original_xml)
    entries = {material.get("name"): material for material in root.findall("Material")}
    for name, maps in changes.items():
        textures = entries[name].find("Textures")
        if textures is None:
            raise ValueError(f"Material has no texture list: {name}")
        for slot, ref in maps.items():
            item = textures.find(f"./Texture[@slot='{slot}']")
            if item is None:
                item = ET.SubElement(textures, "Texture", slot=slot)
            item.set("ref", ref)
    ET.indent(root, space="  ")
    xml = b'<?xml version="1.0" encoding="utf-8"?>\n' + ET.tostring(root, encoding="utf-8") + b"\n"
    native = build_ymat(xml)
    write_updates({
        library: xml,
        MANIFEST: (json.dumps(manifest, ensure_ascii=False, indent=2) + "\n").encode("utf8"),
        native_library: native,
    })
    return {"materials_updated": len(changes),
            "texture_slots_updated": sum(map(len, changes.values()))}


def write_updates(updates):
    originals = {path: path.read_bytes() for path in updates}
    committed = []
    try:
        for path, content in updates.items():
            atomic_replace(path, content)
            committed.append(path)
    except OSError:
        for path in reversed(committed):
            atomic_replace(path, originals[path])
        raise


def atomic_replace(path, content):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as file:
        temporary = Path(file.name)
    try:
        temporary.write_bytes(content)
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


def alias(ref):
    h=hashlib.sha1(ref.lower().encode()).hexdigest()[:10]
    stem=re.sub("[^a-z0-9_]","_",Path(ref).stem.lower())[:35].strip("_")
    return "cp_"+stem+"_"+h

def discover():
    official.configure()
    rows=official.source.instances()
    chosen,_=official.select_meshes(rows)
    frequencies=Counter()
    mesh_slots={}
    unhandled=Counter()
    for ref in chosen:
        doc=read_mesh(ref)
        if doc is None:continue
        mesh_slots[ref]=slot_map(doc)
        for matname,paths in mesh_slots[ref].items():
            for p in paths:
                if any(x in p.lower() for x in SKIP):continue
                if role(p):
                    frequencies[p]+=1
                else:
                    unhandled[p]+=1
    # Preserve multiple channels of frequently used base material families,
    # not a random assortment of unrelated masks.
    selected=sorted(frequencies,key=lambda x:(-frequencies[x],x))[:MAX_EXTRA_TEXTURES]
    return dict(
        schema="northstar.cp77.xbm-direct-textures.v1",
        selected=selected,
        aliases={p:alias(p) for p in selected},
        frequency={p:frequencies[p] for p in selected},
        selected_meshes=len(chosen),
        meshes_with_materials=len(mesh_slots),
        discovered_direct_maps=len(frequencies),
        unhandled_direct_maps=len(unhandled),
        unresolved_material="RED4 multilayer .mlsetup/.mlmask/.mi recursion not implemented",
        skipped_non_pbr_maps=dict(unhandled.most_common(35)))

def plan():
    data=discover()
    SELECT.write_text(json.dumps(data,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return {k:data[k] for k in ("selected_meshes","meshes_with_materials",
                                "discovered_direct_maps","unhandled_direct_maps")}|{
        "selected_source_xbm":len(data["selected"]),"names":data["selected"][:8]}

def compile_materials(chosen_override=None):
    if not SELECT.exists():plan()
    selection=json.loads(SELECT.read_text(encoding="utf-8"))
    available={}
    for ref in selection["selected"]:
        f=PNG/Path(ref).with_suffix(".png")
        try:
            with open(longpath(f),"rb"):pass
        except OSError:
            continue
        available[ref]=f
    if not available:raise RuntimeError("No exported source XBM PNG images")
    previous_manifest=(json.loads(MANIFEST.read_text(encoding="utf8"))
        if MANIFEST.is_file() else {})
    previous_sources=previous_manifest.get("source_texture_map",{})
    texmap={}
    # Keep all previously published YTD entry locations stable; append only
    # newly exported source maps. Sorting the enlarged set would silently
    # reassign existing dictionary entries and break installed materials.
    order_file=PROJECT/"cp77_native_texture_order.json"
    if order_file.is_file():
        order=json.loads(order_file.read_text(encoding="utf-8"))
        if order.get("schema")!="northstar.cp77.texture-packing-order.v1":
            raise ValueError("Invalid native texture packing order manifest")
        keys=order["sources"]
        if len(keys)!=len(set(keys)):
            raise ValueError("Duplicate entries in texture packing order")
        sources=[(ref,available[ref]) for ref in keys if ref in available]
        sources+=sorted((ref,path) for ref,path in available.items()
                        if ref not in set(keys))
    else:
        sources=[(ref,available[ref]) for ref in sorted(previous_sources)
                 if ref in available]
        sources+=sorted((ref,path) for ref,path in available.items()
                        if ref not in previous_sources)
    for batch,offset in enumerate(range(0,len(sources),CHUNK_SIZE)):
        group=sources[offset:offset+CHUNK_SIZE]
        name=f"cp77_extra_{batch:02d}.ytd"
        target=PROJECT/"assets/textures"/name
        target.parent.mkdir(parents=True,exist_ok=True)
        # Cached generated YTDs are eligible for reuse only if every
        # source SHA256 matches the manifest from a completed prior import
        # AND the original native dictionary still verifies its entries.
        unchanged=target.is_file()
        if unchanged:
            for ref,path in group:
                old=previous_sources.get(ref,{})
                if old.get("native_ref")!=("textures/"+name+"@"+alias(ref)):
                    unchanged=False
                    break
                with open(longpath(path),"rb") as source:
                    current=hashlib.sha256(source.read()).hexdigest()
                if old.get("source_sha256")!=current:
                    unchanged=False
                    break
        if unchanged:
            try:
                from tools.dev.verify_cp77_benchmark_materials import texture_names
                unchanged=texture_names(target)=={alias(ref) for ref,_ in group}
            except (OSError,ValueError):
                unchanged=False
        if not unchanged:
            target.write_bytes(pack_ytd([
                (alias(ref),path,role(ref) not in ("base_color","emissive"))
                for ref,path in group]))
        for ref,_ in group:
            texmap[ref]="textures/"+name+"@"+alias(ref)
    materials={}
    official.configure()
    chosen=(chosen_override if chosen_override is not None
            else official.select_meshes(official.source.instances())[0])
    for ref in chosen:
        doc=read_mesh(ref)
        if doc is None:continue
        for matname,paths in slot_map(doc).items():
            chosenmaps={}
            for p in paths:
                if p in texmap:
                    target=role(p)
                    if target and target not in chosenmaps:
                        chosenmaps[target]=texmap[p]
            if not chosenmaps:continue
            matid="red_"+hashlib.sha1((ref+"|"+matname).encode()).hexdigest()[:16]
            materials[ref+"|"+matname]={"material":matid,"maps":chosenmaps,
                                        "source_ref":ref,"source_slot":matname}
    # RED4 MultilayerSetup preview: attach actual colour/normal/roughness
    # from the first MLTemplate layer, preserving the unresolved multilayer
    # and mask dependencies in the provenance manifest.
    mlpath=PROJECT/"cp77_multilayer_binding_manifest.json"
    ml_used=0
    if mlpath.is_file():
        ml=json.loads(mlpath.read_text(encoding="utf-8"))
        for key,source in ml.get("bindings",{}).items():
            mapped={slot:texmap[ref] for slot,ref in source["maps"].items()
                    if ref in texmap}
            if not mapped:continue
            if key in materials:
                for slot,tref in mapped.items():
                    materials[key]["maps"].setdefault(slot,tref)
            else:
                ref,slotname=key.rsplit("|",1)
                matid="red_"+hashlib.sha1(key.encode()).hexdigest()[:16]
                materials[key]={"material":matid,"maps":mapped,
                                "source_ref":ref,"source_slot":slotname,
                                "source_mlsetup":source["source_mlsetup"],
                                "source_template":source["source_template"],
                                "source_blending":"FIRST_LAYER_ONLY"}
            ml_used+=1
    # Resolve external RED4 .mi material instances only when the exact
    # source resource was extracted from this game's archives. Local mesh
    # overrides always win over inherited .mi texture parameters.
    mi_bound=0
    mi_report=PROJECT/"cp77_mi_binding_manifest.json"
    if mi_report.exists():
        mi=json.loads(mi_report.read_text(encoding="utf-8"))
        instances=mi.get("decoded_original_mi_materials",{})
        for key,ref in mi.get("source_material_to_mi",{}).items():
            original=instances.get(ref,{})
            mapped={slot:texmap[red4_ref] for slot,red4_ref
                    in original.get("texture_paths",{}).items()
                    if red4_ref in texmap}
            if not mapped:continue
            if key in materials:
                for slot,reference in mapped.items():
                    materials[key]["maps"].setdefault(slot,reference)
                materials[key]["source_mi"]=ref
            else:
                mesh_ref,slotname=key.rsplit("|",1)
                matid="red_"+hashlib.sha1(key.encode()).hexdigest()[:16]
                materials[key]={
                    "material":matid,"maps":mapped,"source_ref":mesh_ref,
                    "source_slot":slotname,"source_mi":ref,
                    "source_blending":"EXTERNAL_MI_DIRECT_MAPS"}
            mi_bound+=1
    use_authored_primary_maps(materials, texmap)
    from tools.dev.cp77_full_multilayer_materials import (prepare_native_stacks,append_native_layers)
    full_stacks,full_report=prepare_native_stacks(PROJECT,texmap,materials)
    for key,original in previous_manifest.get("bindings",{}).items():
        materials.setdefault(key,original)
    library=PROJECT/"assets/materials/cp77_official.ymat.xml"
    source=library.read_bytes()
    root=ET.fromstring(source)
    existing={m.attrib.get("name"):m for m in root.findall("Material")}
    for config in materials.values():
        name=config["material"]
        if name in existing:
            # An existing authored YMAT must gain newly recovered original
            # maps; never let the source manifest disagree with the XML.
            material=existing[name]
            refs=material.find("Textures")
            if refs is None:refs=ET.SubElement(material,"Textures")
            current={t.get("slot"):t.get("ref") for t in refs.findall("Texture")}
            if current!=config["maps"]:
                for old in list(refs):refs.remove(old)
                for slot,tex in sorted(config["maps"].items()):
                    ET.SubElement(refs,"Texture",slot=slot,ref=tex)
            continue
        material=ET.SubElement(root,"Material",name=name,shader="pbr.default")
        existing[name]=material
        ET.SubElement(material,"Surface",blend="opaque",two_sided="false",alpha_cutoff="0")
        refs=ET.SubElement(material,"Textures")
        for slot,tex in sorted(config["maps"].items()):
            ET.SubElement(refs,"Texture",slot=slot,ref=tex)
        exact_key=config["source_ref"]+"|"+config["source_slot"]
        if exact_key in full_stacks:
            append_native_layers(material,full_stacks[exact_key])
        params=ET.SubElement(material,"Params")
        for slot,kind,value in (("base_color","color","1,1,1,1"),
                                ("roughness","float","0.78"),("metallic","float","0")):
            ET.SubElement(params,"Param",name=slot,type=kind,value=value)
    ET.indent(root,space="  ")
    xml=b'<?xml version="1.0" encoding="utf-8"?>\n'+ET.tostring(root,encoding="utf-8")+b"\n"
    library.write_bytes(xml)
    library.with_suffix("").write_bytes(build_ymat(xml))
    manifest={"schema":"northstar.cp77.direct-material-binding.v1",
        "imported_original_textures":len(available),
        "source_selected":len(selection["selected"]),
        "texture_ytd_count":len(list((PROJECT/"assets/textures").glob("cp77_extra_*.ytd"))),
        "derived_material_bindings":len(materials),
        "multilayer_first_layer_bindings":ml_used,
        "resolved_external_mi_material_bindings":mi_bound,
        "native_full_source_multilayer_stacks":full_report["compiled_material_stacks"],
        "native_full_source_mlmask_dictionaries":full_report["packed_source_mlmasks"],
        "red4_mask_blending_implemented":False,
        "bindings":materials,
        "source_texture_map":{ref:{"native_ref":native,
                                   "source_png":str(available[ref].relative_to(PROJECT)).replace("\\","/"),
                                   "source_sha256":hashlib.sha256(
                                       open(longpath(available[ref]),"rb").read()).hexdigest()}
                                   for ref,native in texmap.items()},
        "unresolved_source_textures":[ref for ref in selection["selected"] if ref not in available],
        "original_red4_multilayer_parity":False,
        "authoring_note":"A source XBM bound to its actual material is preserved; other RED4 material semantics are not recreated."}
    MANIFEST.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    # Commit the immutable packing sequence only after the successful
    # texture and YMAT transaction. Future new XBM entries append, never
    # renumber an earlier native YTD reference.
    if order_file.is_file():
        current=json.loads(order_file.read_text(encoding="utf-8"))
        packed_order=[ref for ref,_ in sources]
        if current["sources"]!=packed_order:
            current["sources"]=packed_order
            order_file.write_text(json.dumps(
                current,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    return {k:manifest[k] for k in ("imported_original_textures",
                                   "derived_material_bindings","texture_ytd_count")}

if __name__=="__main__":
    p=argparse.ArgumentParser()
    actions = p.add_mutually_exclusive_group()
    actions.add_argument("--plan", action="store_true")
    actions.add_argument("--refresh-primary-bindings", action="store_true")
    args = p.parse_args()
    action = compile_materials
    if args.plan:
        action = plan
    elif args.refresh_primary_bindings:
        action = refresh_primary_bindings
    print(json.dumps(action(), ensure_ascii=False, indent=2))

"""Verify material references in the installed benchmark meshes and textures."""
from collections import Counter
import json
import struct
import xml.etree.ElementTree as ET

from tools.convert_ymt_to_ymat import read_nef8
from tools.dev.cp77_glb_parts_to_ydr import source_section_index, verify_parts


def texture_names(path):
    header, _, data = read_nef8(path.read_bytes())
    if struct.unpack_from("<H", header, 8)[0] != 1 or data[:4] != b"NETD":
        raise ValueError(f"Expected a native texture dictionary: {path}")
    count, index, index_size = struct.unpack_from("<IQQ", data, 12)
    if data[index:index + 4] != b"NTDX" or index + index_size > len(data):
        raise ValueError(f"Invalid texture index: {path}")
    stride, _, indexed_count = struct.unpack_from("<HII", data, index + 6)
    entries = struct.unpack_from("<I", data, index + 20)[0]
    names, names_size = struct.unpack_from("<II", data, index + 28)
    if (stride != 64 or count != indexed_count or entries + count * stride > index_size
            or names + names_size > index_size):
        raise ValueError(f"Invalid texture index ranges: {path}")
    result = set()
    for i in range(count):
        name_offset, name_size = struct.unpack_from("<IH", data, index + entries + i * stride + 24)
        if not name_size or name_offset + name_size > names_size:
            raise ValueError(f"Invalid texture name range: {path}")
        begin = index + names + name_offset
        result.add(data[begin:begin + name_size].decode("ascii"))
    if len(result) != count:
        raise ValueError(f"Duplicate texture names: {path}")
    return result


def verify_materials(project, scene):
    assets = project / "assets"
    library = assets / "materials/cp77_official.ymat"
    header, _, xml = read_nef8(library.read_bytes())
    if struct.unpack_from("<H", header, 8)[0] != 4:
        raise ValueError("Expected the native YMAT library")
    if library.with_suffix(".ymat.xml").read_bytes() != xml:
        raise ValueError("Installed native YMAT and authoring XML differ")
    xml_materials=ET.fromstring(xml).findall("Material")
    layers_by_name={
        material.attrib["name"]:material.findall("./Layers/Layer")
        for material in xml_materials}
    materials = {
        material.attrib["name"]: {
            item.attrib["slot"]: item.attrib["ref"]
            for item in material.findall("./Textures/Texture")
        }
        for material in xml_materials
    }
    tracking_path = project / "cp77_additional_material_manifest.json"
    bindings = (json.loads(tracking_path.read_text(encoding="utf8"))["bindings"]
                if tracking_path.is_file() else {})
    multilayer_path = project / "cp77_multilayer_binding_manifest.json"
    multilayer = (json.loads(multilayer_path.read_text(encoding="utf8"))["bindings"]
                  if multilayer_path.is_file() else {})
    counts = Counter()
    dictionaries = {}
    checked_materials = set()
    uncovered_meshes = set()
    placements_by_mesh = Counter(placement["mesh"] for placement in scene["placements"])
    for ref, asset in scene["assets"].items():
        sections = [section["material"] for section in asset["original_sections"]]
        verify_parts(assets / asset["asset_path"], sections)
        counts["drawables"] += 1
        source_slots = asset["source_material_slots"]
        for part_index, section in enumerate(asset["original_sections"]):
            reference = section["material"]
            ordinal = source_section_index(section["mesh_name"], part_index)
            slot = source_slots[ordinal] if ordinal < len(source_slots) else ""
            source_key = ref + "|" + slot
            path, _, name = reference.partition("@")
            if path != "materials/cp77_official.ymat" or name not in materials:
                raise ValueError(f"{asset['asset_path']}: missing YMAT material {reference}")
            textures = materials[name]
            binding = bindings.get(source_key)
            if ((binding and (binding["material"]!=name or binding["maps"] != textures))
                    or (not binding and name.startswith("red_"))):
                raise ValueError(f"{asset['asset_path']}: material provenance mismatch for {name}")
            counts["sections"] += 1
            counts["placed_sections"] += placements_by_mesh[ref]
            if not binding:
                counts["sections_with_shared_fallback_material"] += 1
                uncovered_meshes.add(ref)
            layers=layers_by_name.get(name,[])
            if layers:
                counts["sections_with_native_multilayer"]+=1
                counts["placed_sections_with_native_multilayer"]+=placements_by_mesh[ref]
                counts["native_multilayer_layers"]+=len(layers)
                if binding and binding.get("source_full_multilayer"):
                    counts["sections_with_original_red4_layers"]+=1
            if not textures and not layers:
                counts["sections_without_texture_maps"] += 1
            if "base_color" not in textures and not any(
                    t.attrib.get("slot")=="base_color"
                    for layer in layers
                    for t in layer.findall("./Textures/Texture")):
                counts["sections_without_base_color_map"] += 1
            if binding and source_key in multilayer:
                counts["sections_with_source_multilayer_material"] += 1
            if name in checked_materials:
                continue
            for layer in layers:
                if not layer.attrib.get("id"):
                    raise ValueError("Native multilayer has no stable layer ID")
                mask=layer.attrib.get("mask")
                if not mask:
                    raise ValueError("Original multilayer without mask reference")
                dictionary,sep,entry=mask.partition("@")
                if not sep:
                    raise ValueError("Invalid native multilayer mask selection")
                if dictionary not in dictionaries:
                    dictionaries[dictionary]=texture_names(assets/dictionary)
                if entry not in dictionaries[dictionary]:
                    raise ValueError("Missing original RED4 source mask: "+mask)
                counts["verified_source_mask_refs"]+=1
                for tex in layer.findall("./Textures/Texture"):
                    texture_ref=tex.attrib["ref"]
                    path,sep,item=texture_ref.partition("@")
                    if not sep:
                        raise ValueError("Layer texture without YTD entry")
                    if path not in dictionaries:
                        dictionaries[path]=texture_names(assets/path)
                    if item not in dictionaries[path]:
                        raise ValueError("Invalid original source MLTemplate texture "+texture_ref)
                    counts["verified_layer_texture_refs"]+=1
            for texture in textures.values():
                dictionary, _, entry = texture.partition("@")
                if dictionary not in dictionaries:
                    dictionaries[dictionary] = texture_names(assets / dictionary)
                if entry not in dictionaries[dictionary]:
                    raise ValueError(f"{reference}: missing YTD entry {texture}")
                counts["material_texture_references"] += 1
            checked_materials.add(name)

    variants = sum(
        placement.get("source_mesh_appearance") not in (None, "", "default")
        for placement in scene["placements"]
    )
    return {
        "references_valid": True,
        **dict(counts),
        "used_materials": len(checked_materials),
        "texture_dictionaries": len(dictionaries),
        "drawables_using_shared_fallback_material": len(uncovered_meshes),
        "placements_using_unverified_appearance_variants": variants,
    }

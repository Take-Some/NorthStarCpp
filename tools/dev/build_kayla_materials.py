#!/usr/bin/env python3
"""Build Kayla's YMAT from actual source materials and validate native dependencies.

Run after kayla.ydd and kayla_appearance.ytd have been installed. Default is a
read-only preflight; --apply publishes only Kayla's material library/XML and a
build report. Original body, hair, skin, and animation assets are never changed.
"""
from __future__ import annotations

import argparse
import copy
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

PREFIX = "characters/humanoid/variants/kayla_photo"
LIBRARY = PREFIX + "/materials/kayla.ymat"
TEXTURES = PREFIX + "/textures/kayla_appearance.ytd"
BODY = "characters/humanoid/variants/female_casual_02/materials/distinct_appearance.ymat"
HAIR = "characters/wardrobe/materials/hair_profiles/profiles.ymat"


def require(ok: bool, message: str) -> None:
    if not ok:
        raise ValueError(message)


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def asset_path(shared: Path, logical: str) -> Path:
    path = (shared / logical).resolve()
    require(path.is_relative_to(shared) and ".." not in Path(logical).parts,
            "Unsafe asset reference: " + logical)
    return path


def source_material(path: Path, material_names, unpack_nef8) -> ET.Element:
    material_names(path)
    body, count = unpack_nef8(path.read_bytes(), 4)
    root = ET.fromstring(body)
    require(len(root.findall("Material")) == count, "Source material count differs")
    return root


def replace_albedo(material: ET.Element, ref: str) -> None:
    matches = [t for t in material.findall("Textures/Texture")
               if t.get("slot") == "base_color"]
    require(len(matches) == 1, "Expected one base_color texture: " + material.get("name", ""))
    matches[0].set("ref", ref)


def set_parameter(material: ET.Element, name: str, kind: str, value: str) -> None:
    params = material.find("Params")
    if params is None:
        params = ET.SubElement(material, "Params")
    matches = [p for p in params.findall("Param") if p.get("name") == name]
    require(len(matches) <= 1, "Duplicate material parameter: " + name)
    param = matches[0] if matches else ET.SubElement(params, "Param", name=name)
    param.set("type", kind)
    param.set("value", value)


def make_library(body: ET.Element, hair: ET.Element, hair_mode: str = "solid") -> ET.Element:
    result = ET.Element("YmatMaterialLibrary", version="2",
                        schema="northstarcpp.ymat.material_library.v2")
    for original in body.findall("Material"):
        if original.get("name", "").startswith("hair_pixie_"):
            continue
        material = copy.deepcopy(original)
        name = material.get("name")
        if name in ("face", "face_details"):
            replace_albedo(material, TEXTURES + "@kayla_face_albedo")
        elif name == "shirt_casual_0":
            replace_albedo(material, TEXTURES + "@kayla_shirt_albedo")
            for layers in list(material.findall("Layers")):
                material.remove(layers)
            # The source recipe is silk; its roughness texture averages 121/255.
            # Kayla's cotton tee keeps the original normal map but uses a matte
            # surface instead of inheriting the source's glossy cloth response.
            textures = material.find("Textures")
            for texture in list(textures.findall("Texture")):
                if texture.get("slot") == "roughness":
                    textures.remove(texture)
            set_parameter(material, "roughness", "float", "0.84")
        result.append(material)
    names = {m.get("name") for m in result.findall("Material")}
    require({"face", "face_details", "shirt_casual_0"}.issubset(names),
            "Source body does not contain the expected Kayla material slots")
    matches = [m for m in hair.findall("Material") if m.get("name") == "ginger_copper"]
    require(len(matches) == 1, "Missing or duplicate original ginger_copper material")
    material = copy.deepcopy(matches[0])
    material.set("name", "hair_kayla")
    # Use the supported dielectric path for this photo adaptation. Preserve
    # original copper color, strand alpha, two-sided cards and alpha cutoff.
    # The source pbr.hair/flow paths are experimental and not required here.
    material.set("shader", "pbr.default")
    textures = material.find("Textures")
    for texture in list(textures.findall("Texture")):
        if texture.get("slot") == "hair_flow":
            textures.remove(texture)
    set_parameter(material, "base_color", "color", "1,1,1,1")
    set_parameter(material, "roughness", "float", "0.86")
    set_parameter(material, "metallic", "float", "0")
    if hair_mode == "native_repacked":
        replace_albedo(material, PREFIX + "/textures/kayla_hair.ytd@kayla_hair_albedo")
    if hair_mode in ("solid", "textured_opaque"):
        surface = material.find("Surface")
        surface.set("blend", "opaque")
        surface.set("alpha_cutoff", "0")
    if hair_mode == "solid":
        material.remove(textures)
        set_parameter(material, "base_color", "color", "0.28,0.10,0.045,1")
    result.append(material)
    frame = ET.SubElement(result, "Material", name="glasses_frame", shader="pbr.default")
    ET.SubElement(frame, "Surface", blend="opaque", two_sided="false", alpha_cutoff="0")
    params = ET.SubElement(frame, "Params")
    for name, kind, value in (("base_color", "color", "0.055,0.048,0.042,1"),
                              ("roughness", "float", "0.34"),
                              ("metallic", "float", "0.2")):
        ET.SubElement(params, "Param", name=name, type=kind, value=value)
    ET.indent(result, space="  ")
    return result


def inspect_textures(root: ET.Element, shared: Path, inspector: Path) -> list[dict]:
    required: dict[str, set[str]] = {}
    for element in root.iter():
        for value in element.attrib.values():
            if ".ytd@" in value.lower():
                logical, entry = value.rsplit("@", 1)
                require(logical.lower().endswith(".ytd") and entry,
                        "Malformed texture reference: " + value)
                required.setdefault(logical, set()).add(entry)
    # Missing dictionaries fail before any compilation or publication.
    for logical in required:
        require(asset_path(shared, logical).is_file(), "Missing texture dictionary: " + logical)
    evidence = []
    for logical, requested in sorted(required.items()):
        path = asset_path(shared, logical)
        run = subprocess.run([str(inspector), "inspect", "--input", str(path)],
                             capture_output=True, text=True, encoding="utf-8",
                             errors="replace", timeout=45, cwd=str(shared))
        require(run.returncode == 0, "Native YTD inspection failed: " + logical + "\n" + run.stderr)
        info = json.loads(run.stdout)
        require(info.get("ok") is True, "Native YTD inspector rejected: " + logical)
        entries = info.get("texture_dictionary", {}).get("entries", [])
        available = {entry["name"] for entry in entries}
        require(requested.issubset(available), "Missing YTD entries in " + logical + ": " +
                ", ".join(sorted(requested - available)))
        evidence.append({"path": logical, "sha256": sha(path.read_bytes()),
                         "required_entries": sorted(requested),
                         "dictionary_entries": len(entries)})
    return evidence


def guarded_write(path: Path, data: bytes, expected: str | None) -> None:
    current = sha(path.read_bytes()) if path.is_file() else None
    require(current == expected, "File changed during preflight: " + str(path))
    if current == sha(data):
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, name = tempfile.mkstemp(prefix=path.name + ".", suffix=".tmp", dir=path.parent)
    temporary = Path(name)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        if expected is None:
            os.link(temporary, path)  # Atomic create without replacing a new concurrent file.
        else:
            require(path.is_file() and sha(path.read_bytes()) == expected,
                    "File changed before replacement: " + str(path))
            os.replace(temporary, path)
        require(sha(path.read_bytes()) == sha(data), "Published file checksum differs")
    finally:
        temporary.unlink(missing_ok=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine-root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--ytd-packer", type=Path, help="Native northstar-ytd-packer executable")
    parser.add_argument("--apply", action="store_true", help="Publish preflighted Kayla material files")
    parser.add_argument("--hair-mode", "--hair-diagnostic", dest="hair_mode", choices=("none", "solid", "textured_opaque", "native_repacked"),
                        default="solid", help="Solid copper is the reviewed default; other modes isolate texture/alpha issues")
    args = parser.parse_args()
    engine = args.engine_root.resolve()
    shared = (engine / "engine/northstarcpp/resources/sharedAssets").resolve()
    require(shared.is_dir(), "Engine sharedAssets directory is absent")
    sys.path.insert(0, str(engine / "tools"))
    sys.path.insert(0, str(engine / "tools/dev"))
    from repair_mt28_material_slots import encode_xml_ymat, unpack_nef8
    from asset_pipeline import material_names
    from build_kayla_geometry import read_model

    inspector = args.ytd_packer or (engine.parent / "Tools/toolbelt/first_party/northstar/"
                                  "ytd_packer/bin/northstar-ytd-packer.exe")
    inspector = inspector.resolve()
    require(inspector.is_file(), "Native YTD inspector absent; supply --ytd-packer")
    body_path, hair_path = shared / BODY, shared / HAIR
    library = make_library(source_material(body_path, material_names, unpack_nef8),
                           source_material(hair_path, material_names, unpack_nef8), args.hair_mode)
    names = [m.get("name") for m in library.findall("Material")]
    require(len(names) == len(set(names)), "Duplicate generated material name")
    model_path = shared / PREFIX / "models/kayla.ydd"
    original_model, parts = read_model(model_path)
    refs = {part["material"] for part in parts}
    expected_refs = {LIBRARY + "@" + name for name in names}
    require(refs.issubset(expected_refs), "Model has undefined material references: " +
            ", ".join(sorted(refs - expected_refs)))
    textures = inspect_textures(library, shared, inspector)
    xml = ET.tostring(library, encoding="utf-8", xml_declaration=True) + b"\n"
    packed = encode_xml_ymat(xml, len(names))
    require(unpack_nef8(packed, 4) == (xml, len(names)), "YMAT roundtrip differs")

    report_dir = engine / ".northstarcpp/qa/kayla-character-build"
    report_path = report_dir / "materials_report.json"
    previous_bytes = report_path.read_bytes() if report_path.is_file() else None
    previous = json.loads(previous_bytes) if previous_bytes else {}
    require(not previous or previous.get("schema") == "northstar.kayla.material_build.v1",
            "Unexpected prior Kayla material report")
    old_hashes = {item["path"]: item["sha256"] for item in previous.get("outputs", [])}
    outputs = [(LIBRARY, packed), (LIBRARY + ".xml", xml)]
    guards = {}
    for logical, data in outputs:
        path = shared / logical
        current = sha(path.read_bytes()) if path.is_file() else None
        require(current is None or current == sha(data) or old_hashes.get(logical) == current,
                "Refusing untracked or externally modified material: " + str(path))
        guards[logical] = current
    # The engine's canonical validator inspects the actual staged binary.
    with tempfile.TemporaryDirectory(prefix="kayla-material-check-") as temp:
        candidate = Path(temp) / "kayla.ymat"
        candidate.write_bytes(packed)
        require(material_names(candidate) == names, "Canonical material validation differs")
    report = {
        "schema": "northstar.kayla.material_build.v1",
        "created_utc": datetime.now(timezone.utc).isoformat(),
        "source_materials": [{"path": p, "sha256": sha((shared / p).read_bytes())}
                             for p in (BODY, HAIR)],
        "model": {"path": PREFIX + "/models/kayla.ydd", "sha256": sha(original_model),
                  "parts": len(parts), "material_references": sorted(refs)},
        "materials": names, "hair_source_profile": "ginger_copper",
        "hair_mode": args.hair_mode,
        "appearance_adapter": {"hair_shader": "pbr.default", "hair_roughness": 0.86,
                               "hair_flow": False,
                               "source_hair_alpha_preserved": args.hair_mode not in ("solid", "textured_opaque"),
                               "source_hair_texture_used": args.hair_mode != "solid",
                               "hair_opacity": "opaque" if args.hair_mode in ("solid", "textured_opaque") else "masked",
                               "shirt_roughness": 0.84, "source_shirt_normal_preserved": True},
        "appearance_limitations": (["Hair uses opaque constant warm copper on the adapted real hair mesh; original strand-texture rendering remains unverified."] if args.hair_mode == "solid" else []),
        "texture_dictionaries": textures,
        "outputs": [{"path": p, "bytes": len(d), "sha256": sha(d)} for p, d in outputs],
        "canonical_material_validation": True,
        "native_texture_inspection": True,
        "runtime_visual_verified": False,
    }
    if args.apply:
        require((report_path.read_bytes() if report_path.is_file() else None) == previous_bytes,
                "Build report changed during preflight")
        for logical, data in outputs:
            guarded_write(shared / logical, data, guards[logical])
        require(material_names(shared / LIBRARY) == names, "Published material validation differs")
        guarded_write(report_path, (json.dumps(report, indent=2) + "\n").encode(),
                      sha(previous_bytes) if previous_bytes is not None else None)
    print(json.dumps({"status": "published" if args.apply else "preflight_passed",
                      "hair_mode": args.hair_mode,
                      "materials": len(names), "model_parts": len(parts),
                      "texture_dictionaries": len(textures),
                      "report": str(report_path) if args.apply else None,
                      "runtime_visual_verified": False}, indent=2))
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, ET.ParseError, subprocess.SubprocessError) as exc:
        print("Kayla material build failed: " + str(exc), file=sys.stderr)
        raise SystemExit(1)

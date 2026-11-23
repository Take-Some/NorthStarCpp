#!/usr/bin/env python3
"""Read-only audit of legacy UE4/UE5 package headers and bounded name maps.

Supports ActionRPG's UE4 legacy summary formats -5/-7 and UE5 -8.
Does not decode textures/meshes/Blueprint VM, and never mislabels binary
Unreal data as NorthStar native assets. Original files remain untouched.
"""
from __future__ import annotations

import argparse
from collections import Counter
import json
from pathlib import Path
import struct

TAG = b"\xc1\x83\x2a\x9e"
MAX_HEADER = 48 * 1024 * 1024
MAX_NAMES = 200_000
MAX_STRING = 32_768
KNOWN_CLASSES = {
    "Texture2D", "TextureCube", "TextureRenderTarget2D", "StaticMesh",
    "SkeletalMesh", "Skeleton", "AnimSequence", "AnimMontage",
    "AnimBlueprint", "BlendSpace", "BlendSpace1D", "Material",
    "MaterialInstanceConstant", "MaterialFunction", "PhysicsAsset",
    "Blueprint", "WidgetBlueprint", "DataTable", "CurveFloat",
    "SoundWave", "SoundCue", "ParticleSystem", "NiagaraSystem",
    "LevelSequence", "World", "UserDefinedStruct", "Enum"
}


class PackageDecodeError(ValueError):
    pass


def i32(data: bytes, offset: int) -> int:
    if offset < 0 or offset + 4 > len(data):
        raise PackageDecodeError("Truncated package summary")
    return struct.unpack_from("<i", data, offset)[0]


def string_at(data: bytes, offset: int) -> tuple[str, int]:
    size = i32(data, offset)
    offset += 4
    if not size or abs(size) > MAX_STRING:
        raise PackageDecodeError("Unsafe Unreal serialized FString length")
    length = size if size > 0 else -2 * size
    if offset + length > len(data):
        raise PackageDecodeError("Truncated Unreal FString")
    raw = data[offset:offset + length]
    if size > 0:
        if not raw.endswith(b"\0"):
            raise PackageDecodeError("Unterminated Unreal ANSI FString")
        text = raw[:-1].decode("utf-8", errors="replace")
    else:
        if not raw.endswith(b"\0\0"):
            raise PackageDecodeError("Unterminated Unreal UTF16 FString")
        text = raw[:-2].decode("utf-16le", errors="replace")
    return text, offset + length


def package_summary(path: Path, *, include_names: bool = False) -> dict:
    file_size = path.stat().st_size
    if file_size < 100:
        raise PackageDecodeError("Package is too short")
    with path.open("rb") as file:
        head = file.read(min(file_size, MAX_HEADER))
    if head[:4] != TAG:
        raise PackageDecodeError("Not a little-endian Unreal package")
    legacy = i32(head, 4)
    if not -9 <= legacy <= -5:
        raise PackageDecodeError("Unsupported Unreal legacy version " + str(legacy))
    ue4_version = i32(head, 12)
    ue5_version = i32(head, 16) if legacy <= -8 else 0
    ptr = 16 + (4 if legacy <= -8 else 0)
    licensee_version = i32(head, ptr)
    custom_versions_count = i32(head, ptr + 4)
    if not 0 <= custom_versions_count <= 4096:
        raise PackageDecodeError("Unreasonable custom version count")
    ptr += 8 + custom_versions_count * 20
    if ptr + 16 >= len(head):
        raise PackageDecodeError("Truncated custom version table")
    header_size = i32(head, ptr)
    ptr += 4
    if not 0 < header_size <= file_size:
        raise PackageDecodeError("Invalid package header size")
    stored_name, ptr = string_at(head, ptr)
    package_flags = struct.unpack_from("<I", head, ptr)[0]
    ptr += 4
    name_count = i32(head, ptr)
    name_offset = i32(head, ptr + 4)
    if not 0 <= name_count <= MAX_NAMES:
        raise PackageDecodeError("Unsafe name map count")
    if not 0 <= name_offset <= min(header_size, len(head)):
        raise PackageDecodeError("Name table outside package header")
    cursor = name_offset
    names = []
    legacy_name_hash = legacy <= -6
    for _ in range(name_count):
        name, cursor = string_at(head, cursor)
        if legacy_name_hash:
            cursor += 4  # Serialized name-case and noncase hashes in UE4 -6+.
        if cursor > min(header_size, len(head)):
            raise PackageDecodeError("Name map overflows package header")
        names.append(name)
    candidates = sorted(set(names) & KNOWN_CLASSES)
    game_refs = sorted(set(
        n.split(".", 1)[0] for n in names
        if n.startswith("/Game/") and len(n) <= 512
    ))
    result = {
        "file": path.name,
        "bytes": file_size,
        "legacy_file_version": legacy,
        "ue4_package_version": ue4_version,
        "ue5_package_version": ue5_version,
        "licensee_version": licensee_version,
        "custom_version_count": custom_versions_count,
        "header_bytes": header_size,
        "stored_package_name": stored_name,
        "name_count": name_count,
        "name_map_end": cursor,
        "class_symbols": candidates,
        "game_path_candidates": game_refs
    }
    if include_names:
        result["names"] = names
    return result


def audit(source: Path, output: Path) -> dict:
    source = source.resolve()
    content = source / "Content"
    if not content.is_dir() or len(list(source.glob("*.uproject"))) != 1:
        raise ValueError("Expected an Unreal project containing Content and one .uproject")
    packages = sorted(p for p in content.rglob("*")
                      if p.is_file() and p.suffix.lower() in (".uasset", ".umap"))
    paths = {("/Game/" + p.relative_to(content).with_suffix("").as_posix())
             for p in packages}
    report = []
    errors = []
    versions = Counter()
    classes = Counter()
    external_refs = Counter()
    for file in packages:
        relative = file.relative_to(source).as_posix()
        try:
            item = package_summary(file)
            item["source"] = relative
            # Names contain possible links, not authoritative dependency objects.
            # The package import map must later confirm each reference.
            item["external_path_candidates"] = [
                ref for ref in item["game_path_candidates"] if ref not in paths
            ][:200]
            versions[(item["legacy_file_version"],
                      item["ue4_package_version"],
                      item["ue5_package_version"])] += 1
            for cls in item["class_symbols"]:
                classes[cls] += 1
            external_refs.update(item["external_path_candidates"])
            report.append(item)
        except (PackageDecodeError, UnicodeError, struct.error) as exc:
            errors.append({"source":relative, "reason":str(exc)})
    result = {
        "schema": "northstar.unreal_package_audit.v1",
        "source_root": str(source),
        "packages_total":len(packages),
        "packages_parsed":len(report),
        "parse_errors":errors,
        "versions": [
            {"legacy":legacy,"ue4":ue4,"ue5":ue5,"count":amount}
            for (legacy,ue4,ue5),amount in sorted(versions.items())
        ],
        "class_symbols":dict(sorted(classes.items())),
        "external_reference_candidates_top":external_refs.most_common(50),
        "status":"read-only header/name-map audit, NOT asset conversion",
        "packages":report
    }
    output.parent.mkdir(parents=True,exist_ok=True)
    output.write_text(json.dumps(result,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
    return {"packages_total":len(packages),"packages_parsed":len(report),
            "errors":len(errors),"versions":result["versions"],
            "class_symbols":dict(classes),
            "top_external_candidates":external_refs.most_common(12),
            "report":str(output)}


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source",required=True,type=Path)
    parser.add_argument("--output",required=True,type=Path)
    args=parser.parse_args()
    print(json.dumps(audit(args.source,args.output),indent=2,ensure_ascii=False))

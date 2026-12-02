#!/usr/bin/env python3
"""Emit the cooked wardrobe catalog as bounded, manifest-owned SDK data.

The asset cooker calls write_catalog_sdk() with its complete catalog. The CLI
only republishes existing repository.json data; it never converts model assets.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import tempfile

MAX_MODULE_BYTES = 24 * 1024  # Reserve space below the SDK's 32 KiB source gate.
MAIN_MODULE = "character/wardrobe_catalog.js"
PART_MODULE = re.compile(r"character/wardrobe_catalog_part_[a-z]+[.]js\Z")
HEADER = (
    "    // Generated wardrobe data; do not edit individual SDK fragments.\n"
    "    // Emitter: tools/dev/generate_wardrobe_catalog.py; data: characters/wardrobe/repository.json.\n"
)


def _json(value: object) -> str:
    return json.dumps(value, ensure_ascii=True, allow_nan=False, separators=(",", ":"))


def _expression(value: object) -> str:
    # JSON.parse preserves JSON keys such as __proto__ as ordinary data and
    # keeps escaped source strings from becoming executable JavaScript.
    return "JSON.parse(" + _json(_json(value)) + ")"


def _suffix(index: int) -> str:
    result = ""
    index += 1
    while index:
        index, letter = divmod(index - 1, 26)
        result = chr(ord("a") + letter) + result
    return result


def _fits_budget(data: bytes) -> bool:
    # A CRLF Git checkout must remain below the same limit.
    return len(data) + data.count(b"\n") <= MAX_MODULE_BYTES


def render_catalog_modules(catalog: dict) -> dict[str, bytes]:
    """Preserve every value and array order in one catalog, bounded by bytes."""
    if not isinstance(catalog, dict) or any(not isinstance(key, str) for key in catalog):
        raise TypeError("Wardrobe catalog must be an object with string keys")
    scaffold = {key: [] if isinstance(value, list) else value
                for key, value in catalog.items()}
    initial = (HEADER + "    const WardrobeCatalog = " + _expression(scaffold) + ";\n").encode("utf-8")
    if not _fits_budget(initial):
        raise ValueError("Wardrobe catalog metadata exceeds the SDK fragment budget")
    modules = {MAIN_MODULE: initial}

    def append_source(key: str, entries: list) -> bytes:
        return (HEADER + "    WardrobeCatalog[" + _json(key) + "].push(..." +
                _expression(entries) + ");\n").encode("utf-8")

    def flush(data: bytes) -> None:
        name = "character/wardrobe_catalog_part_" + _suffix(len(modules) - 1) + ".js"
        modules[name] = data

    for key, entries in catalog.items():
        if not isinstance(entries, list):
            continue
        pending = []
        encoded = b""
        for index, entry in enumerate(entries):
            candidate = append_source(key, pending + [entry])
            if not _fits_budget(candidate):
                if not pending:
                    raise ValueError(f"Wardrobe catalog {key}[{index}] exceeds the SDK fragment budget")
                flush(encoded)
                pending = []
                candidate = append_source(key, [entry])
                if not _fits_budget(candidate):
                    raise ValueError(f"Wardrobe catalog {key}[{index}] exceeds the SDK fragment budget")
            pending.append(entry)
            encoded = candidate
        if pending:
            flush(encoded)
    return modules


def _read_optional(path: Path) -> bytes | None:
    return path.read_bytes() if path.exists() else None


def _replace(path: Path, data: bytes, expected: bytes | None) -> None:
    if _read_optional(path) != expected:
        raise RuntimeError(f"Catalog output changed during generation: {path}")
    if data == expected:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    pending = None
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent, prefix=path.name + ".",
                                         suffix=".pending", delete=False) as stream:
            pending = Path(stream.name)
            stream.write(data)
        if _read_optional(path) != expected:
            raise RuntimeError(f"Catalog output changed during generation: {path}")
        os.replace(pending, path)
    finally:
        if pending is not None and pending.exists():
            pending.unlink()


def write_catalog_sdk(api_root: Path, catalog: dict, *, verify: bool = False) -> list[str]:
    """Publish only the catalog's contiguous manifest group and owned files."""
    api_root = Path(api_root)
    rendered = render_catalog_modules(catalog)
    manifest_path = api_root / "manifest.json"
    manifest_bytes = manifest_path.read_bytes()
    manifest = json.loads(manifest_bytes)
    names = manifest.get("modules")
    if manifest.get("schemaVersion") != 1 or not isinstance(names, list):
        raise ValueError("Expected SDK manifest schemaVersion 1 with ordered modules")
    if any(not isinstance(name, str) for name in names) or names.count(MAIN_MODULE) != 1:
        raise ValueError("SDK manifest must contain exactly one wardrobe catalog anchor")
    owned = [name for name in names if name == MAIN_MODULE or PART_MODULE.fullmatch(name)]
    start = names.index(MAIN_MODULE)
    if len(set(owned)) != len(owned) or names[start:start + len(owned)] != owned:
        raise ValueError("Wardrobe catalog manifest modules must form one contiguous group")
    updated = names[:start] + list(rendered) + names[start + len(owned):]
    stale = set(owned) - rendered.keys()
    originals = {name: _read_optional(api_root / name) for name in set(owned) | rendered.keys()}
    marker = HEADER.encode()
    for name in owned:
        if name != MAIN_MODULE and originals[name] is not None and not originals[name].replace(b"\r\n", b"\n").startswith(marker):
            raise ValueError(f"Refusing to replace or clean up an unowned catalog fragment: {name}")
    for name in rendered:
        if name not in owned and originals[name] is not None and not originals[name].replace(b"\r\n", b"\n").startswith(marker):
            raise ValueError(f"Refusing to replace an unowned catalog fragment: {name}")
    def matches(name: str, data: bytes) -> bool:
        return originals[name] is not None and originals[name].replace(b"\r\n", b"\n") == data
    if verify:
        if updated != names or stale or any(not matches(name, data) for name, data in rendered.items()):
            raise ValueError("Wardrobe SDK data is stale: run tools/dev/generate_wardrobe_catalog.py")
        return list(rendered)
    # Preflight every existing target before publishing any new fragment.
    for name, expected in originals.items():
        if _read_optional(api_root / name) != expected:
            raise RuntimeError(f"Catalog output changed during generation: {name}")
    if manifest_path.read_bytes() != manifest_bytes:
        raise RuntimeError("SDK manifest changed during wardrobe generation")
    for name, data in rendered.items():
        if not matches(name, data):
            _replace(api_root / name, data, originals[name])
    if updated != names:
        manifest["modules"] = updated
        newline = "\r\n" if b"\r\n" in manifest_bytes else "\n"
        data = (json.dumps(manifest, indent=2) + "\n").replace("\n", newline).encode("utf-8")
        _replace(manifest_path, data, manifest_bytes)
    for name in stale:
        target = api_root / name
        if _read_optional(target) != originals[name]:
            raise RuntimeError(f"Catalog fragment changed before cleanup: {name}")
        if target.exists():
            target.unlink()
    return list(rendered)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", required=True, type=Path, help="sharedAssets/api directory")
    parser.add_argument("--catalog", type=Path, help="Existing repository.json; defaults beside the API")
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    source = args.catalog or args.root.parent / "characters/wardrobe/repository.json"
    catalog = json.loads(source.read_text("utf-8"))
    modules = write_catalog_sdk(args.root, catalog, verify=args.verify)
    print(f"Wardrobe SDK: {len(modules)} bounded modules " + ("verified" if args.verify else "generated"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Deterministic NorthStar Pack (.nsp v2, raw DEFLATE) builder and verifier."""
from __future__ import annotations
import argparse
import hashlib
import re
import time
import os
import subprocess
from xml.etree import ElementTree as ET
from pathlib import Path
import struct
import tempfile
import zlib

MAGIC = b"NSPK\r\n\x1a\n"
HEADER = struct.Struct("<8sIIQQII")
RECORD_V1 = struct.Struct("<HHQQII")
# v2: name bytes, method, offset, decoded size, encoded size, CRC32, reserved.
RECORD = struct.Struct("<HHQQQII")
METHOD_STORE = 0
METHOD_DEFLATE = 1
VERSION = 2
MAX_FILE = 256 * 1024 * 1024
MAX_INDEX = 64 * 1024 * 1024
MAX_FILES = 1_000_000
EXCLUDE_NAMES = {".git", "__pycache__", ".DS_Store"}
ALIGN = 16
PACK_GROUPS = ("audio", "textures", "models", "system", "api")


def pack_group(name: str) -> str:
    """Split by VFS namespace while keeping each asset's original path."""
    prefix = name.split("/", 1)[0].lower()
    if prefix == "api":
        return "api"
    if prefix == "audio" or name.lower().endswith(
        (".nac", ".wav", ".ogg", ".flac", ".mp3", ".opus")):
        return "audio"
    if prefix in ("textures", "materials"):
        return "textures"
    if prefix in ("models", "characters", "vehicles", "prefabs",
                  "collisions", "animations", "cinematics"):
        return "models"
    return "system"



def local_licensed_game_asset(relative: Path) -> bool:
    """Private Rockstar imports may be mounted locally by the editor, but
    must never enter redistributable NorthStar NSP packages."""
    parts = tuple(part.lower() for part in relative.parts)
    if len(parts)>=3 and parts[:2]==("audio","weather") and parts[-1].endswith(".nac"):
        return True  # Local GTA V audio cannot enter distributable NSP archives.
    if len(parts)==3 and parts[:2]==("models","vehicle_lab"):
        if parts[2].startswith("prop_traffic_") and parts[2].endswith(".ydr"):
            return True
    return parts in {
        ("materials","original_traffic.ymat"),
        ("materials","original_traffic.ymat.xml"),
        ("textures","vehicle_lab","original_traffic.ytd"),
    }



def safe_path(text: str) -> None:
    raw = text.encode("utf-8", "strict")
    if not raw or len(raw) > 4096 or "\\" in text or "\x00" in text:
        raise ValueError(f"Invalid virtual asset path: {text!r}")
    for segment in text.split("/"):
        if not segment or segment.endswith((".", " ")) or len(segment.encode()) > 4096:
            raise ValueError(f"Invalid virtual asset component: {text!r}")
        if any(c in segment for c in ':<>"|?*') or any(ord(c) < 32 for c in segment):
            raise ValueError(f"Invalid virtual asset component: {text!r}")


def inventory(source: Path) -> list[tuple[str, Path, int, int]]:
    if not source.is_dir():
        raise FileNotFoundError(f"Shared assets source is missing: {source}")
    files = []
    for path in source.rglob("*"):
        relative = path.relative_to(source)
        if local_licensed_game_asset(relative):
            continue
        if any(part in EXCLUDE_NAMES for part in relative.parts):
            continue
        # Character source research files (PAK/ICE/VRAM) are not runtime assets.
        # Avoid packaging proprietary, redundant raw game data in shared NSPs.
        if ((len(relative.parts)>=2 and relative.parts[:2]==("characters","tmp")) or
            (relative.parts and relative.parts[0]=="characters" and
                "source" in relative.parts[1:]) or
            (len(relative.parts)>=3 and relative.parts[:2]==("textures","sky") and
                "source" in relative.parts[2:])):
            continue
        if path.is_symlink():
            raise ValueError(f"Symlinks are not supported in NSP: {path}")
        if not path.is_file() or ".bak" in path.name.lower() or path.name.endswith(("~", ".tmp")):
            continue
        name = relative.as_posix()
        safe_path(name)
        size = path.stat().st_size
        if size > MAX_FILE:
            raise ValueError(f"Asset exceeds 256 MiB: {name}")
        crc = 0
        with path.open("rb") as handle:
            for part in iter(lambda: handle.read(1024 * 1024), b""):
                crc = zlib.crc32(part, crc)
        files.append((name, path, size, crc & 0xFFFFFFFF))
    files.sort(key=lambda x: x[0].encode("utf-8"))
    if len(files) > MAX_FILES:
        raise ValueError("Too many assets")
    if len({x[0].casefold() for x in files}) != len(files):
        raise ValueError("Case-insensitive virtual asset path collision")
    return files


def layout(files: list[tuple[str, Path, int, int]],
           entries: list[tuple[int, int, int]]) -> bytes:
    """Build v2 index from (method, archive offset, stored byte length)."""
    if len(files) != len(entries):
        raise ValueError("NSP entry count mismatch")
    index = bytearray()
    for (name, _, size, crc), (method, offset, packed_size) in zip(files, entries):
        encoded = name.encode("utf-8")
        if len(encoded) > 65535:
            raise ValueError(f"Asset name too long: {name}")
        index += RECORD.pack(len(encoded), method, offset, size, packed_size, crc, 0)
        index += encoded
    if len(index) > MAX_INDEX:
        raise ValueError("NSP index exceeds 64 MiB")
    return bytes(index)


def build_qt_icon_resource(source: Path, directory: Path, rcc: Path) -> Path:
    """Create external Qt resource data, preserving existing :/ URLs.

    The generated .rcc is packed INSIDE NSP, not embedded in any executable.
    """
    icon_root = source / "icons"
    document = ET.Element("RCC", version="1.0")
    groups = (
        ("assetBrowser", "/northstar/icons", "assetBrowser/"),
        ("terrain", "/northstar/icons", "terrain/"),
        ("playIcons", "/northstar/play", ""),
    )
    for folder, prefix, alias_prefix in groups:
        images = sorted((icon_root / folder).glob("*.png"))
        if not images:
            raise ValueError(f"Required Qt icon group missing: {folder}")
        group = ET.SubElement(document, "qresource", prefix=prefix)
        for image in images:
            record = ET.SubElement(group, "file",
                                   alias=alias_prefix + image.name)
            record.text = image.resolve().as_posix()
    qrc = directory / "northstar_ui_icons.qrc"
    bundle = directory / "northstar_ui_icons.rcc"
    ET.ElementTree(document).write(qrc, encoding="utf-8", xml_declaration=True)
    result = subprocess.run(
        [str(rcc), "--binary", "-o", str(bundle), str(qrc)],
        capture_output=True, text=True, errors="replace", timeout=60)
    if result.returncode or not bundle.is_file() or bundle.stat().st_size == 0:
        raise RuntimeError("Qt RCC compilation failed: " +
                           (result.stderr or result.stdout)[-2000:])
    return bundle


def pack(source: Path, output: Path, *, qt_rcc: Path | None = None,
         asset_registry: Path | None = None,
         files_override: list[tuple[str, Path, int, int]] | None = None) -> tuple[int, int]:
    files = list(files_override) if files_override is not None else inventory(source)
    if asset_registry is not None and files_override is None:
        import json
        from asset_pipeline import validate_inventory, verify_registry
        registry = json.loads(asset_registry.read_text(encoding="utf-8"))
        verify_registry(source, registry)
        validate_inventory(registry, files)
    with tempfile.TemporaryDirectory(prefix="northstar-ui-rcc-") as ui_temp:
        if qt_rcc is not None:
            generated = build_qt_icon_resource(source, Path(ui_temp), qt_rcc)
            extra = "ui/northstar_ui_icons.rcc"
            size = generated.stat().st_size
            with generated.open("rb") as src:
                checksum = 0
                for chunk in iter(lambda: src.read(1024 * 1024), b""):
                    checksum = zlib.crc32(chunk, checksum)
            files.append((extra, generated, size, checksum & 0xFFFFFFFF))
            files.sort(key=lambda item: item[0].encode("utf-8"))
            if len({item[0].casefold() for item in files}) != len(files):
                raise ValueError("Generated Qt resource collides with source asset")
        return _write_pack(files, output)


def _write_pack(files: list[tuple[str, Path, int, int]],
                 output: Path) -> tuple[int, int]:
    # The index length depends only on filenames: reserve it up front and
    # stream compressed members directly into the final staging file.
    index_length = sum(RECORD.size + len(name.encode("utf-8"))
                       for name, _, _, _ in files)
    if index_length > MAX_INDEX:
        raise ValueError("NSP index exceeds 64 MiB")
    output.parent.mkdir(parents=True, exist_ok=True)
    fd, temp_name = tempfile.mkstemp(prefix=output.name + ".", suffix=".tmp",
                                     dir=output.parent)
    try:
        with os.fdopen(fd, "wb+") as out:
            payload = HEADER.size + index_length
            out.write(HEADER.pack(MAGIC, VERSION, 0, index_length, payload,
                                  len(files), 0))
            # Reserve the index so variable compressed sizes never need an
            # in-memory archive or a second temporary payload.
            out.write(b"\0" * index_length)
            entries: list[tuple[int, int, int]] = []
            for name, path, size, crc in files:
                aligned = (out.tell() + ALIGN - 1) & ~(ALIGN - 1)
                out.write(b"\0" * (aligned - out.tell()))
                offset = out.tell()
                checksum = 0
                decoded = 0
                encoder = zlib.compressobj(level=6, wbits=-zlib.MAX_WBITS)
                with path.open("rb") as src:
                    for chunk in iter(lambda: src.read(1024 * 1024), b""):
                        decoded += len(chunk)
                        checksum = zlib.crc32(chunk, checksum)
                        out.write(encoder.compress(chunk))
                    out.write(encoder.flush())
                if decoded != size or (checksum & 0xFFFFFFFF) != crc:
                    raise ValueError(f"Asset changed during packing: {name}")
                packed = out.tell() - offset
                method = METHOD_DEFLATE
                if packed >= size:
                    # Already compressed or empty: raw storage saves space
                    # and preserves efficient range reads in AssetManager.
                    out.truncate(offset)
                    out.seek(offset)
                    method = METHOD_STORE
                    packed = 0
                    second_crc = 0
                    with path.open("rb") as src:
                        for chunk in iter(lambda: src.read(1024 * 1024), b""):
                            packed += len(chunk)
                            second_crc = zlib.crc32(chunk, second_crc)
                            out.write(chunk)
                    if packed != size or (second_crc & 0xFFFFFFFF) != crc:
                        raise ValueError(f"Asset changed during packing: {name}")
                entries.append((method, offset, packed))
            index = layout(files, entries)
            if len(index) != index_length:
                raise ValueError("NSP index size changed")
            out.seek(HEADER.size)
            out.write(index)
            out.flush()
            os.fsync(out.fileno())
        verify(Path(temp_name))
        os.replace(temp_name, output)
    finally:
        if os.path.exists(temp_name):
            os.unlink(temp_name)
    return len(files), output.stat().st_size


def resolve_active(path: Path) -> Path:
    """Resolve and validate the active immutable NSP reference."""
    if path.suffix != ".active":
        return path
    selected = path.read_text(encoding="ascii").strip()
    stem = path.stem
    allowed = {"northstar_shared", *(f"northstar_{g}" for g in PACK_GROUPS)}
    if stem not in allowed or not re.fullmatch(
            re.escape(stem) + r"\.[0-9a-f]{20}\.nsp", selected):
        raise ValueError("Invalid active NSP pointer")
    resolved = path.parent / selected
    if not resolved.is_file():
        raise FileNotFoundError(f"Active NSP is missing: {resolved}")
    return resolved


def publish_active(source: Path, pointer: Path, *,
                   qt_rcc: Path | None = None,
                   asset_registry: Path | None = None,
                   files_override: list[tuple[str, Path, int, int]] | None = None) -> tuple[int, int, Path]:
    """Publish immutable content first, then atomically switch the active pointer."""
    import secrets
    stem = pointer.stem
    if pointer.suffix != ".active" or stem not in (
            "northstar_shared", *(f"northstar_{g}" for g in PACK_GROUPS)):
        raise ValueError("Unsupported NSP active pointer")
    pointer.parent.mkdir(parents=True, exist_ok=True)
    staging = pointer.parent / (stem + ".stage." + secrets.token_hex(8) + ".tmp")
    try:
        count, size = pack(source, staging, qt_rcc=qt_rcc,
                           asset_registry=asset_registry, files_override=files_override)
        digest = hashlib.sha256()
        with staging.open("rb") as stream:
            for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                digest.update(chunk)
        filename = stem + "." + digest.hexdigest()[:20] + ".nsp"
        immutable = pointer.parent / filename
        if immutable.exists():
            existing = hashlib.sha256()
            with immutable.open("rb") as stream:
                for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                    existing.update(chunk)
            if existing.digest() != digest.digest():
                raise ValueError("NSP version-hash collision")
            staging.unlink()
        else:
            os.replace(staging, immutable)
        fd, temp_name = tempfile.mkstemp(
            prefix=pointer.name + ".", suffix=".tmp", dir=pointer.parent)
        try:
            with os.fdopen(fd, "w", encoding="ascii", newline="\n") as output:
                output.write(filename + "\n")
                output.flush()
                os.fsync(output.fileno())
            for attempt in range(8):
                try:
                    os.replace(temp_name, pointer)
                    break
                except PermissionError:
                    if os.name != "nt" or attempt == 7:
                        raise
                    time.sleep(0.025 * (attempt + 1))
        finally:
            if os.path.exists(temp_name):
                os.unlink(temp_name)
        # Old versions stay available to existing readers. Windows may deny
        # removal of files that old processes still hold; that is harmless.
        versions = sorted(pointer.parent.glob(stem + ".*.nsp"),
                          key=lambda file: file.stat().st_mtime_ns, reverse=True)
        for obsolete in versions[3:]:
            if obsolete != immutable:
                try:
                    obsolete.unlink()
                except OSError:
                    pass
        return count, size, immutable
    finally:
        if staging.exists():
            staging.unlink()


def publish_groups(source: Path, directory: Path, *,
                   qt_rcc: Path | None = None,
                   asset_registry: Path | None = None) -> list[tuple[str, int, int, Path]]:
    """Pack five discoverable .nsp archives from a verified sharedAssets snapshot."""
    files = inventory(source)
    if asset_registry is not None:
        import json
        from asset_pipeline import validate_inventory, verify_registry
        registry = json.loads(asset_registry.read_text(encoding="utf-8"))
        verify_registry(source, registry)
        validate_inventory(registry, files)
    with tempfile.TemporaryDirectory(prefix="northstar-pack-groups-") as temp:
        if qt_rcc is not None:
            generated = build_qt_icon_resource(source, Path(temp), qt_rcc)
            name = "ui/northstar_ui_icons.rcc"
            if any(entry[0].casefold() == name.casefold() for entry in files):
                raise ValueError("Generated UI resource collides with a source asset")
            content = generated.read_bytes()
            files.append((name, generated, len(content), zlib.crc32(content) & 0xFFFFFFFF))
        files.sort(key=lambda item: item[0].encode("utf-8"))
        grouped = {group: [] for group in PACK_GROUPS}
        for item in files:
            grouped[pack_group(item[0])].append(item)
        result = []
        for group in PACK_GROUPS:
            target = directory / f"northstar_{group}.nsp"
            count, size = _write_pack(grouped[group], target)
            result.append((group, count, size, target))
        return result


def _crc_member(inp, method: int, size: int, packed_size: int) -> int:
    checksum = 0
    remaining = packed_size
    decoded = 0
    inflater = zlib.decompressobj(wbits=-zlib.MAX_WBITS) if method == METHOD_DEFLATE else None
    while remaining:
        chunk = inp.read(min(remaining, 1024 * 1024))
        if not chunk:
            raise ValueError("Truncated NSP payload")
        remaining -= len(chunk)
        if inflater is None:
            decoded += len(chunk)
            checksum = zlib.crc32(chunk, checksum)
            continue
        pending = chunk
        while pending:
            try:
                output = inflater.decompress(pending, 1024 * 1024)
            except zlib.error as exc:
                raise ValueError("Invalid NSP DEFLATE stream") from exc
            decoded += len(output)
            if decoded > size:
                raise ValueError("NSP decoded size exceeds index")
            checksum = zlib.crc32(output, checksum)
            pending = inflater.unconsumed_tail
            if inflater.eof:
                if pending or inflater.unused_data or remaining:
                    raise ValueError("Trailing NSP compressed payload")
                break
        if inflater.eof and remaining:
            raise ValueError("Trailing NSP compressed payload")
    if inflater is not None and not inflater.eof:
        raise ValueError("Truncated NSP DEFLATE stream")
    if decoded != size or (method == METHOD_STORE and size != packed_size):
        raise ValueError("NSP decoded size mismatch")
    return checksum & 0xFFFFFFFF


def verify(path: Path) -> tuple[int, int]:
    path = resolve_active(path)
    with path.open("rb") as inp:
        header = inp.read(HEADER.size)
        if len(header) != HEADER.size:
            raise ValueError("Truncated NSP header")
        magic, version, flags, length, payload, count, reserved = HEADER.unpack(header)
        total = path.stat().st_size
        record = RECORD_V1 if version == 1 else RECORD
        if (magic != MAGIC or version not in (1, VERSION) or flags or reserved or
                length > MAX_INDEX or count > MAX_FILES or
                payload < HEADER.size + length or payload > total or
                count * record.size > length):
            raise ValueError("Invalid NSP header")
        index = inp.read(length)
        if len(index) != length:
            raise ValueError("Truncated NSP index")
        cursor = 0
        last = b""
        end = payload
        for i in range(count):
            if cursor + record.size > length:
                raise ValueError("Truncated index entry")
            if version == 1:
                name_length, method, offset, size, crc, flags = record.unpack_from(index, cursor)
                packed_size = size
            else:
                name_length, method, offset, size, packed_size, crc, flags = record.unpack_from(index, cursor)
            cursor += record.size
            raw = index[cursor:cursor+name_length]
            if (not name_length or len(raw) != name_length or flags or
                    (version == 1 and method != METHOD_STORE) or
                    method not in (METHOD_STORE, METHOD_DEFLATE)):
                raise ValueError("Invalid index record")
            name = raw.decode("utf-8")
            safe_path(name)
            cursor += name_length
            if (i and raw <= last) or offset < end or size > MAX_FILE or                     packed_size > total - offset or (method == METHOD_STORE and size != packed_size):
                raise ValueError("Invalid index order or payload bounds")
            last = raw
            end = offset + packed_size
            inp.seek(offset)
            checksum = _crc_member(inp, method, size, packed_size)
            if checksum != crc:
                raise ValueError(f"Checksum mismatch: {name}")
        if cursor != length:
            raise ValueError("Trailing index bytes")
        return count, total


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--root", type=Path)
    ap.add_argument("--out", type=Path)
    ap.add_argument("--verify", type=Path)
    ap.add_argument("--publish-groups", action="store_true",
                    help="Publish audio, textures, models, system and API groups")
    ap.add_argument("--publish-active", action="store_true",
                    help="Publish an immutable NSP and its active pointer")
    ap.add_argument("--qt-rcc", type=Path, help="Qt resource compiler for UI icons")
    ap.add_argument("--asset-registry", type=Path,
                    help="Validate stable IDs and source hashes before packing")
    args = ap.parse_args()
    if args.verify:
        count, size = verify(args.verify)
        print(f"Verified NSP: {count} assets, {size} bytes")
    else:
        if not args.root or not args.out:
            ap.error("--root and --out are required for packing")
        if args.publish_groups:
            for group, count, size, immutable in publish_groups(
                    args.root, args.out, qt_rcc=args.qt_rcc,
                    asset_registry=args.asset_registry):
                print(f"Packed NSP v2 {group}: {count} assets, {size} bytes -> {immutable}")
        elif args.publish_active:
            count, size, immutable = publish_active(
                args.root, args.out, qt_rcc=args.qt_rcc,
                asset_registry=args.asset_registry)
            print(f"Published NSP v2: {count} assets, {size} bytes -> {immutable}; active={args.out}")
        else:
            count, size = pack(args.root, args.out, qt_rcc=args.qt_rcc,
                               asset_registry=args.asset_registry)
            print(f"Packed NSP v2: {count} assets, {size} bytes -> {args.out}")


if __name__ == "__main__":
    main()

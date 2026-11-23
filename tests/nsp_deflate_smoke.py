#!/usr/bin/env python3
"""NSP v2 DEFLATE and legacy v1 integrity/ABI regression."""
from __future__ import annotations
import argparse
import random
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from pack_nsp import (MAGIC, HEADER, RECORD, RECORD_V1, METHOD_DEFLATE,
                      METHOD_STORE, pack, verify)


def old_v1(root: Path, destination: Path) -> None:
    files = sorted((f.relative_to(root).as_posix(), f.read_bytes())
                   for f in root.rglob("*") if f.is_file())
    length = sum(RECORD_V1.size + len(name.encode()) for name, _ in files)
    offset = HEADER.size + length
    records = bytearray()
    payload = bytearray()
    for name, data in files:
        aligned = (offset + 15) & ~15
        payload.extend(bytes(aligned-offset))
        offset = aligned
        records.extend(RECORD_V1.pack(len(name.encode()), 0, offset, len(data),
                                      zlib.crc32(data), 0))
        records.extend(name.encode())
        payload.extend(data)
        offset += len(data)
    destination.write_bytes(HEADER.pack(MAGIC, 1, 0, length,
                                       HEADER.size + length, len(files), 0)
                            + records + payload)


def run(helper: Path | None, dll: Path | None) -> None:
    with tempfile.TemporaryDirectory(prefix="northstar-nsp-v2-") as directory:
        path = Path(directory)
        source = path / "src"
        (source / "prefabs/weapon").mkdir(parents=True)
        (source / "models").mkdir()
        # Large highly compressible file forces multiple DEFLATE output blocks.
        original = (b'{"weapon":"mini14","material":"steel"}\\n' * 5000)
        (source / "prefabs/weapon/rifle_mini14.nprefab").write_bytes(original)
        (source / "models/skydome.ydd").write_bytes(b"SKYDOME" * 5000)
        noise = bytes(random.Random(243).randrange(256) for _ in range(4096))
        (source / "random.dat").write_bytes(noise)
        (source / "empty.dat").write_bytes(b"")
        archive = path / "data.nsp"
        count, total = pack(source, archive)
        assert count == 4 and verify(archive) == (count, total)
        data = archive.read_bytes()
        magic, version, _, index_bytes, _, _, _ = HEADER.unpack_from(data)
        assert magic == MAGIC and version == 2
        cursor = HEADER.size
        methods: dict[str, int] = {}
        compressed: tuple[int, int] | None = None
        while cursor < HEADER.size + index_bytes:
            name_len, method, off, decoded, packed, crc, reserved = RECORD.unpack_from(data, cursor)
            name = data[cursor + RECORD.size:cursor + RECORD.size + name_len].decode()
            assert not reserved
            methods[name] = method
            if method == METHOD_DEFLATE:
                payload = data[off:off+packed]
                assert zlib.crc32(zlib.decompress(payload, -15)) == crc
                if name.endswith(".nprefab"):
                    assert zlib.decompress(payload, -15) == original
                    compressed = (off, packed)
            cursor += RECORD.size + name_len
        assert methods["prefabs/weapon/rifle_mini14.nprefab"] == METHOD_DEFLATE
        assert methods["empty.dat"] == METHOD_STORE
        assert METHOD_STORE in methods.values()
        assert compressed is not None
        damaged = bytearray(data)
        off, packed = compressed
        damaged[off + packed//2] ^= 0x5a
        invalid = path / "corrupt.nsp"
        invalid.write_bytes(damaged)
        try:
            verify(invalid)
        except ValueError:
            pass
        else:
            raise AssertionError("Corrupt DEFLATE member was accepted")
        legacy = path / "legacy.nsp"
        old_v1(source, legacy)
        assert verify(legacy) == (4, legacy.stat().st_size)
        if helper and dll:
            for archive_path in (archive, legacy):
                result = subprocess.run([str(helper), str(dll), str(archive_path),
                                         str(source)],
                                        capture_output=True, text=True,
                                        timeout=30)
                if result.returncode:
                    raise AssertionError(
                        f"Native VFS failed for {archive_path.name}: {result.stdout} {result.stderr}")
                print(f"{archive_path.name}: {result.stdout.strip()}")
        print(f"NSP DEFLATE v2: PASS; files={count}, compressed_bytes={total}, "
              f"legacy_v1=PASS, corruption_rejected=PASS")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--helper", type=Path)
    parser.add_argument("--dll", type=Path)
    args = parser.parse_args()
    run(args.helper, args.dll)

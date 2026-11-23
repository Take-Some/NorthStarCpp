#!/usr/bin/env python3
"""Convert a locally extracted WolvenKit GLB to native NorthStar NEF8 YDR.

Strictly preserves original triangle topology, positions, normals and UV0.
Materials remain references to an explicitly authored NorthStar YMAT, not
fabricated Cyberpunk PBR shader equivalence. No copyrighted assets in Git.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.dev.convert_rustsea_native import verify
from tools.dev.create_vehicle_lab_art import strict_native_ydr

ELEMENTS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
COMPONENTS = {5120: ("b", 1), 5121: ("B", 1), 5122: ("h", 2),
              5123: ("H", 2), 5125: ("I", 4), 5126: ("f", 4)}


def glb_data(path: Path):
    raw = path.read_bytes()
    if len(raw) < 32 or raw[:4] != b"glTF":
        raise ValueError("Expected binary glTF 2.0 (.glb)")
    magic, version, length = struct.unpack_from("<III", raw, 0)
    if version != 2 or length != len(raw):
        raise ValueError("Invalid GLB version/length")
    offset = 12
    objects = {}
    while offset < len(raw):
        if offset + 8 > len(raw):
            raise ValueError("Truncated GLB chunk")
        size, kind = struct.unpack_from("<II", raw, offset)
        offset += 8
        if size < 0 or offset + size > len(raw):
            raise ValueError("GLB chunk outside file")
        objects[kind.to_bytes(4, 'little')] = raw[offset:offset+size]
        offset += size
    if b"JSON" not in objects or b"BIN\0" not in objects:
        raise ValueError("GLB needs embedded JSON and binary buffer")
    data = json.loads(objects[b"JSON"])
    return data, objects[b"BIN\0"]


def extract_accessor(data, blob, index):
    obj = data["accessors"][index]
    if "sparse" in obj or "bufferView" not in obj:
        raise ValueError("Unsupported sparse/constant glTF accessor")
    kind = obj["componentType"]
    fmt, component_size = COMPONENTS[kind]
    count = ELEMENTS[obj["type"]]
    view = data["bufferViews"][obj["bufferView"]]
    if view.get("buffer", 0) != 0:
        raise ValueError("Only one embedded BIN buffer is supported")
    stride = view.get("byteStride", count*component_size)
    if stride < count*component_size:
        raise ValueError("Too-small buffer stride")
    offset = view.get("byteOffset", 0)+obj.get("byteOffset", 0)
    rows = []
    for i in range(obj["count"]):
        at = offset+i*stride
        if at+count*component_size > len(blob):
            raise ValueError("GLB accessor overflows binary data")
        row = struct.unpack_from("<"+fmt*count, blob, at)
        rows.append(row)
    return rows


def to_native(path: Path, output: Path, material: str) -> dict:
    doc, blob = glb_data(path)
    vertices = []
    indices = []
    for mesh in doc.get("meshes", []):
        for prim in mesh.get("primitives", []):
            if prim.get("mode", 4) != 4:
                raise ValueError("Only TRIANGLES primitives can be imported")
            attr = prim["attributes"]
            pos = extract_accessor(doc, blob, attr["POSITION"])
            normals = (extract_accessor(doc, blob, attr["NORMAL"]) if "NORMAL" in attr
                       else [(0., 1., 0.)]*len(pos))
            uv = (extract_accessor(doc, blob, attr["TEXCOORD_0"]) if "TEXCOORD_0" in attr
                  else [(0., 0.)]*len(pos))
            if not(len(pos)==len(normals)==len(uv)):
                raise ValueError("Mismatched GLB vertex attribute counts")
            base = len(vertices)
            for p, n, t in zip(pos, normals, uv):
                vertex = (*p[:3], *n[:3], *t[:2])
                if not all(math.isfinite(a) for a in vertex):
                    raise ValueError("Nonfinite GLB vertex component")
                vertices.append(vertex)
            if "indices" not in prim:
                local_indices = list(range(len(pos)))
            else:
                local_indices = [row[0] for row in extract_accessor(doc, blob, prim["indices"])]
            if len(local_indices)%3 or any(i<0 or i>=len(pos) for i in local_indices):
                raise ValueError("Invalid GLB triangles")
            indices.extend(base+i for i in local_indices)
    if not vertices or not indices:
        raise ValueError("No renderable geometry in GLB")
    output.parent.mkdir(parents=True, exist_ok=True)
    raw = strict_native_ydr(output.stem, material, vertices, indices)
    output.write_bytes(raw)
    details = verify(output, material)
    details.update(source_glb_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                   authored_material=material, source_glb=str(path), native_ydr=str(output))
    return details


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--material", default="materials/cp77_street.ymat@concrete")
    args = parser.parse_args()
    print(json.dumps(to_native(args.input, args.output, args.material), indent=2))

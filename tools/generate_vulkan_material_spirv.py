#!/usr/bin/env python3
"""Build native Vulkan material/WorldSurface SPIR-V from builtInShaders/.

This is the COMPLETE generator for material_spirv.hpp (including CSM
variants and runtime Material Graph GLSL), not a partial legacy header
generator. Both clean rebuild and explicit invocation produce identical
symbols; the authored source files remain in builtInShaders/vulkan/.
"""
from __future__ import annotations

import os
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path

from builtin_shaders import REPOSITORY, shader_path

OUTPUT = (
    REPOSITORY / "engine/northstarcpp/modules/render/vulkan/material_spirv.hpp"
)
SHADOW = shader_path("shadow_pcss_filter.glsl")
SHADER_VARIANTS = (
    ("material.vert", "material_vertex", ()),
    ("material_rigid.vert", "material_rigid_vertex", ()),
    ("material_rigid.vert", "rigid_shadow_vertex", ("NS_RIGID_SHADOW=1",)),
    ("rigid_shadow_alpha.frag", "rigid_shadow_alpha_fragment", ()),
    ("material.frag", "material_fragment", ()),
    # Compile the dedicated water MRT variants at build time as well as
    # embedding their source for authored Material Graph combinations.
    ("material.frag", "material_water_temporal_fragment", ("NS_WATER_TEMPORAL=1",)),
    ("material.frag", "material_water_temporal_fragment_csm",
     ("NS_WATER_TEMPORAL=1", "NS_FORWARD_CSM=1")),
    ("material.frag", "material_gbuffer_fragment", ("NS_GBUFFER=1",)),
    ("material.frag", "material_gbuffer_fragment_v2",
     ("NS_GBUFFER=1", "NS_GBUFFER_V2=1")),
    ("material_skin.comp", "material_skin_compute", ()),
    ("character_deformation.comp", "character_deformation_compute", ()),
    ("world.vert", "world_vertex", ()),
    ("world.frag", "world_fragment", ()),
    ("world.frag", "world_fragment_csm", ("NS_FORWARD_CSM=1",)),
    ("material.frag", "material_fragment_csm", ("NS_FORWARD_CSM=1",)),
)


def locate_glslc() -> str:
    compiler = shutil.which("glslc")
    if compiler:
        return compiler
    sdk = os.environ.get("VULKAN_SDK")
    if sdk:
        candidate = Path(sdk) / "Bin/glslc.exe"
        if candidate.is_file():
            return str(candidate)
    raise RuntimeError("Vulkan glslc unavailable; use installed Vulkan SDK")


def main() -> None:
    compiler = locate_glslc()
    output = [
        "#pragma once",
        "// Generated from engine/northstarcpp/builtInShaders/ using",
        "// tools/generate_vulkan_material_spirv.py. Do not hand-edit.",
        "#include <cstdint>",
        "namespace northstarcpp::render::vulkan::shaders {",
    ]
    with tempfile.TemporaryDirectory(prefix="northstar-native-materials-") as tmp:
        for source_name, symbol, defines in SHADER_VARIANTS:
            source = shader_path(source_name)
            path = Path(tmp) / (symbol + ".spv")
            subprocess.run(
                [compiler, "-O", "--target-env=vulkan1.3",
                 "-I", str(SHADOW.parent),
                 *(f"-D{value}" for value in defines),
                 str(source), "-o", str(path)],
                check=True,
            )
            data = path.read_bytes()
            if len(data) < 20 or len(data) % 4:
                raise RuntimeError("Malformed SPIR-V: " + str(source))
            words = struct.unpack("<" + "I" * (len(data) // 4), data)
            if words[0] != 0x07230203:
                raise RuntimeError("Bad SPIR-V magic: " + str(source))
            output.append(f"inline constexpr std::uint32_t {symbol}[]={{")
            for i in range(0, len(words), 8):
                output.append(
                    "    " + ",".join(f"0x{x:08x}u" for x in words[i:i+8]) + ","
                )
            output.append("};")

    fragment = shader_path("material.frag").read_text(encoding="utf-8")
    # Shaderc's runtime Material Graph compiler has no filesystem include
    # handler: expand the same PCSS GLSL used in native glslc compilation.
    include = '#include "shadow_pcss_filter.glsl"'
    if fragment.count(include) != 1:
        raise RuntimeError("Expected exactly one shared PCSS include")
    fragment = fragment.replace(
        include, SHADOW.read_text(encoding="utf-8")
    ).rstrip("\n")
    if ')NSG"' in fragment or not fragment.startswith("#version 450\n"):
        raise RuntimeError("Invalid dynamic Material Graph raw-string GLSL")
    output.append('inline constexpr char material_fragment_glsl[] = R"NSG(')
    output[-1] += fragment.splitlines()[0]
    output.extend(fragment.splitlines()[1:])
    output.append(')NSG";')
    output.append("} // namespace northstarcpp::render::vulkan::shaders")
    OUTPUT.write_text("\n".join(output) + "\n", encoding="utf-8")
    print(f"Generated complete native Material Graph SPIR-V: {OUTPUT}")


if __name__ == "__main__":
    main()

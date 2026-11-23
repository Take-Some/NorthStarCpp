#!/usr/bin/env python3
"""Prevent missing gpu_sky UBO contract in dynamically composed Vulkan GLSL.

The GPU sky shader is not a standalone .frag: Material Graph builds it by
injecting sharedAssets/shaders/sky/atmosphere.glsl before material.frag::main.
Compile every actual preprocessor configuration, including forward CSM.
"""
from __future__ import annotations

import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
from builtin_shaders import shader_path
VK = ROOT / "engine/northstarcpp/modules/render/vulkan"
SKY = ROOT / "engine/northstarcpp/resources/sharedAssets/shaders/sky/atmosphere.glsl"
SKY_HEADER = ROOT / "engine/northstarcpp/modules/render/shared/sky/engine_sky_generated.hpp"
MATERIAL_HEADER = VK / "material_spirv.hpp"


def embedded(header: Path, symbol: str, delimiter: str) -> str:
    contents = header.read_text(encoding="utf-8")
    pattern = (
        r"inline constexpr char " + re.escape(symbol)
        + r"\[\]\s*=\s*R\"" + re.escape(delimiter)
        + r"\((.*?)\)" + re.escape(delimiter) + r"\";"
    )
    match = re.search(pattern, contents, flags=re.S)
    if not match:
        raise RuntimeError(f"Embedded shader '{symbol}' missing from {header}")
    return match.group(1)


def main() -> int:
    if len(sys.argv) != 2:
        print("Usage: vulkan_sky_material_glsl_smoke.py <glslc>", file=sys.stderr)
        return 2
    original = shader_path("material.frag").read_text(encoding="utf-8")
    original = original.replace('#include "shadow_pcss_filter.glsl"',
        shader_path("shadow_pcss_filter.glsl").read_text(encoding="utf-8"))
    atmosphere = SKY.read_text(encoding="utf-8")
    if embedded(MATERIAL_HEADER, "material_fragment_glsl", "NSG").rstrip() != original.rstrip():
        raise AssertionError("Embedded dynamic material.frag is stale")
    if embedded(SKY_HEADER, "sky_atmosphere_glsl", "NS_SKY_SHADER").rstrip() != atmosphere.rstrip():
        raise AssertionError("Embedded GPU atmosphere shader is stale")
    if not original.startswith("#version 450\n"):
        raise AssertionError("Vulkan Material Graph source has no GLSL 450 version directive")

    with tempfile.TemporaryDirectory(prefix="northstar-sky-glsl-") as td:
        for name, extra_defines in {
            "forward": [],
            "forward_csm": ["NS_FORWARD_CSM"],
            "gbuffer": ["NS_GBUFFER"],
            "gbuffer_csm": ["NS_GBUFFER", "NS_FORWARD_CSM"],
        }.items():
            defines = ["#define NS_GPU_SKY 1"] + [
                f"#define {flag} 1" for flag in extra_defines
            ]
            glsl = original.replace(
                "#version 450\n",
                "#version 450\n" + "\n".join(defines) + "\n",
                1,
            )
            main_pos = glsl.index("void main() {")
            glsl = glsl[:main_pos] + atmosphere + "\n" + glsl[main_pos:]
            src = Path(td) / (name + ".frag")
            src.write_text(glsl, encoding="utf-8")
            out = src.with_suffix(".spv")
            process = subprocess.run(
                [
                    sys.argv[1], "-O", "--target-env=vulkan1.3",
                    "-fshader-stage=frag", str(src), "-o", str(out),
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            if process.returncode:
                raise RuntimeError(
                    f"GPU Sky Material Graph [{name}] failed:\n{process.stderr}"
                )
            if not out.is_file() or out.stat().st_size < 32:
                raise RuntimeError(f"No Sky SPIR-V emitted for {name}")
            print(f"PASS Vulkan GPU Sky Material Graph: {name}")

    print("PASS GPU Sky GLSL/UBO source + generated-header parity (4 variants)")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (AssertionError, RuntimeError) as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(1) from exc

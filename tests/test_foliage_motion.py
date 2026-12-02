#!/usr/bin/env python3
"""Compile/run the actual GPU motion helper and CPU factory in isolation.

This verifies geometry invariants, not GPU speed or visual quality. Only vector
operations and unrelated API types are adapted; shipping motion code is included
directly. Native shader compilation and GPU validation remain separate gates.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MATERIALS = ROOT / "engine/northstarcpp/builtInShaders/vulkan/materials"


def source_contracts() -> dict:
    vertex = (MATERIALS / "material_rigid.vert").read_text(encoding="utf-8")
    fragment = (MATERIALS / "rigid_shadow_alpha.frag").read_text(encoding="utf-8")
    generator = (ROOT / "tools/generate_vulkan_material_spirv.py").read_text(encoding="utf-8")
    move = vertex.index("position.xyz=foliage.position;")
    assert vertex.count("ns_foliage_deform(") == 1
    assert move < vertex.index("gl_Position = matrices.light_vp")
    assert move < vertex.index("vec3 delta = position.xyz - push_data.eye.xyz;")
    assert "layout(offset=12672) vec4 foliage_frame" in vertex
    assert "vec4 foliage_trail[16]" in vertex
    for location, name in ((7, "foliage_bend_anchor"), (8, "foliage_gradient_height"), (9, "foliage_response")):
        assert f"layout(location={location}) in vec4 {name};" in vertex
    assert "gpu_sky.wind_world.xy" not in vertex
    assert "camera_world.xyz" not in vertex
    for offset, type_name, name in ((4, "uint", "material_flags"), (8, "float", "alpha_cutoff"), (12, "float", "tint_alpha")):
        assert f"layout(offset={offset}) {type_name} {name};" in fragment
    assert "cascade" not in fragment
    assert "layout(set=1,binding=0) uniform sampler2D albedo_sampler;" in fragment
    assert "max(params.alpha_cutoff,packed_cutoff)" in fragment
    assert '("rigid_shadow_alpha.frag", "rigid_shadow_alpha_fragment", ())' in generator
    return {"status": "pass", "shared_color_shadow_deformation": True,
            "private_tail_offset": 12672, "private_tail_bytes": 272,
            "shadow_fragment_push_offsets": [4, 8, 12]}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default=shutil.which("g++") or shutil.which("clang++"))
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if not args.compiler:
        parser.error("g++ or clang++ is required; alternatively pass --compiler")
    result = {"source_contracts": source_contracts()}
    with tempfile.TemporaryDirectory(prefix="northstar-foliage-test-") as temporary:
        directory = Path(temporary)
        include = directory / "northstarcpp"
        include.mkdir()
        (include / "fixture.hpp").write_text("""#pragma once
struct NorthStarRenderCube {float rotation[9]{};float size=1;};
namespace northstarcpp {
// Adversarial synthetic constructor: production float3 has a user-provided
// constructor, whose default values are not assumed by this isolated test.
// This deliberately nonzero default catches an implicit-zero calm bend.
struct Vector3 {
    float x,y,z;
    Vector3():x(0),y(1),z(0){}
    Vector3(float a,float b,float c):x(a),y(b),z(c){}
};
struct FoliageWindResponse {float strength,stiffness,max_bend_m,anchor;};
struct MeshAsset {Vector3 minimum,maximum;};
struct SkyWindSample {double x_mps=0,z_mps=0,speed_mps=0,gust_multiplier=1,y_mps=0;};
}
""", encoding="utf-8")
        for name in ("material.hpp", "mesh_asset.hpp", "sky_wind.hpp"):
            (include / name).write_text('#pragma once\n#include "fixture.hpp"\n', encoding="utf-8")
        executable = directory / ("foliage_motion_test.exe" if __import__("os").name == "nt" else "foliage_motion_test")
        command = [args.compiler, "-std=c++17", "-O2", "-Wall", "-Wextra", "-pedantic",
                   "-I", str(directory), str(ROOT / "tests/foliage_motion_test.cpp"), "-o", str(executable)]
        compile_result = subprocess.run(command, capture_output=True, text=True, check=True)
        run = subprocess.run([str(executable)], capture_output=True, text=True, check=True)
        result["numeric"] = json.loads(run.stdout)
        result["compiler_diagnostics"] = compile_result.stderr
        result["limitations"] = ["CPU vector adapter is not a GPU performance benchmark.",
                                 "Factory vector default constructor is adversarial synthetic; it does not assert production constructor values.",
                                 "Native GLSL compilation and live GPU validation are separate.",
                                 "Normal correction differentiates height shear; spatial field derivatives are approximated."]
    output = json.dumps(result, indent=2, ensure_ascii=False) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(output, encoding="utf-8")
    print(output, end="")


if __name__ == "__main__":
    main()

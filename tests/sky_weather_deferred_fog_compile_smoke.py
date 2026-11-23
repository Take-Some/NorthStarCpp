#!/usr/bin/env python3
"""Compile actual D3D12/Vulkan deferred-lighting fog shader sources."""
import ctypes
import re
import subprocess
import sys
import tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tests"))
from sky_hlsl_compile_smoke import COMPILE,blob_bytes,release
sys.path.insert(0,str(ROOT/"tools"))
from generate_vulkan_material_spirv import locate_glslc
from builtin_shaders import shader_path

def main():
    hlsl=ROOT/"engine/northstarcpp/modules/render/shared/deferred/deferred_hlsl.hpp"
    match=re.search(r'deferred_light_shader\[\]\s*=\s*R"\((.*?)\)";',
        hlsl.read_text("utf8"),re.DOTALL)
    if not match:raise RuntimeError("Could not locate actual deferred HLSL")
    source=match.group(1).encode("utf8")
    assert b"yDelta" in source and b"exp(yDelta)" in source
    shader=ctypes.c_void_p()
    errors=ctypes.c_void_p()
    try:
        hr=COMPILE(source,len(source),b"NorthStar deferred weather",
            None,None,b"deferred_ps",b"ps_5_0",1<<11,0,
            ctypes.byref(shader),ctypes.byref(errors))
        if hr<0:raise RuntimeError(blob_bytes(errors).decode("utf8","replace"))
        assert blob_bytes(shader)[:4]==b"DXBC"
        print("PASS D3D12 deferred weather integral (ps_5_0)")
    finally:
        release(shader)
        release(errors)
    path=shader_path("deferred_resolve.frag")
    assert "yDelta" in path.read_text("utf8")
    with tempfile.TemporaryDirectory(prefix="northstar-fog-deferred-") as tmp:
        output=Path(tmp)/"fog.spv"
        subprocess.run([locate_glslc(),"--target-env=vulkan1.3",
            "-fshader-stage=frag",
            "-I",str(shader_path("shadow_pcss_filter.glsl").parent),
            str(path),"-o",str(output)],check=True)
        assert output.read_bytes()[:4]==b"\x03\x02\x23\x07"
        print("PASS Vulkan deferred weather integral (SPIR-V fragment)")
if __name__=="__main__":main()

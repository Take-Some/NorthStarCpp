#!/usr/bin/env python3
"""Compile optional depth-collision shaders; compile does not imply GPU integration."""
import ctypes
import sys
import subprocess
import tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tests"))
from sky_hlsl_compile_smoke import COMPILE,blob_bytes,release
sys.path.insert(0,str(ROOT/"tools"))
from builtin_shaders import shader_path
from generate_vulkan_material_spirv import locate_glslc

def main():
    src=shader_path("vfx_particles_depth_collision.hlsl","d3d12").read_bytes()
    out=ctypes.c_void_p()
    errors=ctypes.c_void_p()
    try:
        result=COMPILE(src,len(src),b"NorthStar weather GPU collisions",
            None,None,b"main",b"cs_5_0",1<<11,0,
            ctypes.byref(out),ctypes.byref(errors))
        if result<0:
            raise RuntimeError(blob_bytes(errors).decode('utf8','replace')
                               if errors else "Unknown HLSL compile failure")
        assert blob_bytes(out)[:4]==b"DXBC"
        print("PASS D3D12 HLSL compute collision cs_5_0")
    finally:
        release(out)
        release(errors)
    with tempfile.TemporaryDirectory(prefix="northstar-weather-depth-") as tmp:
        out=Path(tmp)/"weather_depth.spv"
        subprocess.run([locate_glslc(),"--target-env=vulkan1.3",
            "-fshader-stage=comp",str(shader_path("vfx_particles_depth_collision.comp")),
            "-o",str(out)],check=True)
        assert out.read_bytes()[:4]==b"\x03\x02\x23\x07"
        print("PASS Vulkan GLSL SPIR-V compute collision")
if __name__=="__main__":main()

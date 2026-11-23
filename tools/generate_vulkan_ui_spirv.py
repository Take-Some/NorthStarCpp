#!/usr/bin/env python3
"""Generate built-in Qt/CEF-independent Vulkan overlay shader binaries."""
from __future__ import annotations
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path
from builtin_shaders import REPOSITORY, shader_path

OUTPUT=REPOSITORY/"engine/northstarcpp/modules/render/vulkan/ui_overlay_spirv.hpp"

def main() -> None:
    compiler=shutil.which("glslc")
    if not compiler:
        raise RuntimeError("Missing glslc; install Vulkan SDK")
    lines=[
        "#pragma once",
        "// Generated from builtInShaders/vulkan/ui/ (do not hand-edit).",
        "#include <cstdint>",
        "namespace northstarcpp::render::vulkan::shaders {",
    ]
    with tempfile.TemporaryDirectory(prefix="northstar-ui-shaders-") as temp:
        for filename,symbol in (("ui_overlay.vert","ui_vert"),
                                ("ui_overlay.frag","ui_frag")):
            path=Path(temp)/(symbol+".spv")
            subprocess.run([
                compiler,"-O","--target-env=vulkan1.3",
                str(shader_path(filename)),"-o",str(path)],check=True)
            data=path.read_bytes()
            if len(data)<20 or len(data)%4:
                raise RuntimeError(f"Invalid compiled UI shader: {filename}")
            words=struct.unpack("<"+"I"*(len(data)//4),data)
            if words[0]!=0x07230203:
                raise RuntimeError(f"Malformed UI SPIR-V: {filename}")
            lines.append(f"inline constexpr std::uint32_t {symbol}[]={{")
            for i in range(0,len(words),8):
                lines.append("    "+",".join(f"0x{w:08x}u" for w in words[i:i+8])+",")
            lines.append("};")
    lines.append("} // namespace northstarcpp::render::vulkan::shaders")
    OUTPUT.write_text("\n".join(lines)+"\n",encoding="utf-8")
    print(f"Generated built-in Vulkan UI SPIR-V: {OUTPUT}")

if __name__=="__main__":
    main()

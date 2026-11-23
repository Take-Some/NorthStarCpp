#!/usr/bin/env python3
"""Real swapchain readback acceptance for the NorthStar CEF Vulkan menu.
No synthetic images, no Pillow dependency. Run after the GPU QA passes.
"""
from __future__ import annotations
from pathlib import Path
import argparse
import struct

def read_frame(path: Path):
    data=path.read_bytes()
    if len(data)<54 or data[:2]!=b"BM":
        raise ValueError(f"Invalid GPU BMP: {path}")
    width,height=struct.unpack_from("<ii",data,18)
    start=struct.unpack_from("<I",data,10)[0]
    bits=struct.unpack_from("<H",data,28)[0]
    if bits!=32 or not (64<=width<=3840 and 64<=height<=2160):
        raise ValueError(f"Invalid GPU readback format: {path}")
    length=width*height*4
    if len(data)<start+length:
        raise ValueError(f"Truncated GPU BMP: {path}")
    return data[start:start+length],width,height

def pixel_difference(a: bytes,b: bytes,width: int,height: int):
    count=0;total=0.0;different=0
    for y in range(85,min(730,height),6):
        for x in range(480,min(1290,width),6):
            offset=((height-1-y)*width+x)*4
            diff=sum(abs(a[offset+c]-b[offset+c]) for c in range(3))/3
            total+=diff;count+=1
            different+=diff>6
    return total/count,different/count

def verify(folder: Path):
    captures={}
    for mode in ("neon","signal","bypass"):
        captures[mode]=read_frame(folder/f"showcase_{mode}.bmp")
    dimensions={(w,h) for _,w,h in captures.values()}
    if len(dimensions)!=1:
        raise AssertionError("GPU captures have different dimensions")
    _,w,h=captures["neon"]
    results={}
    for name in ("neon","signal"):
        mean,part=pixel_difference(captures[name][0],captures["bypass"][0],w,h)
        results[name]=(mean,part)
        if name=="neon" and part<=0.08:
            raise AssertionError("Neon shader made no measurable UI change")
        if name=="signal" and part<=0.75:
            raise AssertionError("Signal shader did not change enough UI pixels")
        print(f"PASS {name.upper()} vs BYPASS: mean RGB difference={mean:.3f}, "
              f"changed pixels={part:.1%}, resolution={w}x{h}")
    log=(folder/"qa_hot_switch.log").read_text("utf-8",errors="replace")
    required=(
        "Project Vulkan UI shader loaded: ui/northstar_neon.frag.spv",
        "Project Vulkan UI shader loaded: ui/northstar_signal.frag.spv",
        "Project Vulkan UI shader reset: default",
    )
    for text in required:
        if text not in log:
            raise AssertionError("Missing real Player shader switch: "+text)
    if "northstarcpp.frame_profile" not in log:
        raise AssertionError("No full-scene Player frame profile")
    if "[FATAL]" in log or "[ERROR]" in log:
        raise AssertionError("Player recorded a fatal/error while switching")
    print("PASS in-process SPIR-V shader hot-switch, default reset and Player GPU profile")
    return results

if __name__=="__main__":
    cli=argparse.ArgumentParser()
    cli.add_argument("qa_dir",type=Path)
    verify(cli.parse_args().qa_dir)

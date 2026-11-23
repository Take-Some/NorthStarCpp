#!/usr/bin/env python3
"""Verify final scene + HTML/CSS compositor output from real GPU readback.
No Pillow dependency; no fabricated frames. Run after QA Player GPU captures.
"""
from __future__ import annotations
import argparse
from pathlib import Path
import struct

def read_bmp(path: Path):
    data=path.read_bytes()
    if len(data)<54 or data[:2]!=b"BM":
        raise ValueError(f"{path}: invalid BMP signature")
    offset=struct.unpack_from("<I",data,10)[0]
    width,height=struct.unpack_from("<ii",data,18)
    depth=struct.unpack_from("<H",data,28)[0]
    if width<64 or height<64 or width>3840 or height>2160 or depth!=32:
        raise ValueError(f"{path}: unexpected dimensions or color depth")
    if len(data)<offset+4*width*height:
        raise ValueError(f"{path}: truncated BMP pixel data")
    return data[offset:offset+4*width*height],width,height

def rgb(pixels: bytes,width: int,height: int,x: int,y: int):
    at=4*((height-1-y)*width+x)
    b,g,r=pixels[at:at+3]
    return r,g,b

def changed_fraction(a: bytes,b: bytes,w: int,h: int,y0: int,y1: int):
    total=0
    changed=0
    for y in range(y0,y1,7):
        for x in range(0,w,7):
            i=4*((h-1-y)*w+x)
            total+=1
            if any(abs(a[i+c]-b[i+c])>8 for c in range(3)):
                changed+=1
    return changed/total

def verify(folder: Path):
    results={}
    for provider in ("d3d12","vulkan"):
        opaque,w,h=read_bmp(folder/f"final_frame_{provider}.bmp")
        alpha,w2,h2=read_bmp(folder/f"final_translucent_{provider}.bmp")
        if (w,h)!=(w2,h2):
            raise AssertionError(f"{provider}: mismatched capture dimensions")
        opaque_bg=rgb(opaque,w,h,5,5)
        if opaque_bg!=(24,33,50):
            raise AssertionError(f"{provider}: opaque HTML overlay background missing: {opaque_bg}")
        # A real 3D scene exists behind the lower HTML layer, and becomes
        # visible when the project authors rgba(...,0.35).
        world=rgb(alpha,w,h,120,h*3//4)
        if sum(abs(world[c]-opaque_bg[c]) for c in range(3))<30:
            raise AssertionError(f"{provider}: translucent layer did not expose scene: {world}")
        upper=changed_fraction(opaque,alpha,w,h,0,h//6)
        lower=changed_fraction(opaque,alpha,w,h,h//5,h)
        if upper<0.2 or lower<0.5:
            raise AssertionError(f"{provider}: insufficient pixels changed under translucency")
        results[provider]={"size":(w,h),"opaque_background":opaque_bg,
                           "world_sample":world,"top_changed":round(upper,3),
                           "world_changed":round(lower,3)}
    # Same UI geometry is expected, not identical full-scene lighting:
    # scene/postfx parity remains a distinct production gate.
    for provider,stats in results.items():
        print(f"PASS {provider} final GPU scene+CEF readback: {stats}")
    return results

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("folder",type=Path)
    args=parser.parse_args()
    verify(args.folder)

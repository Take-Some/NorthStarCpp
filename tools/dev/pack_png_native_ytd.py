#!/usr/bin/env python3
"""Lossless-resolution PNG8 -> native NETD/YTD.

Unlike the old vehicle-art helper, this never resizes a source texture to
512x512. Supports the exact WolvenKit exported PNG formats: 8-bit RGBA and
8-bit greyscale, non-interlaced, all PNG row filters. No external PNG library.
"""
from __future__ import annotations
from pathlib import Path
import struct
import zlib
from blake3 import blake3

def longpath(p):
    p=Path(p).absolute()
    return "\\\\?\\"+str(p) if len(str(p))>=230 and not str(p).startswith("\\\\?\\") else str(p)

def png_rgba(path):
    with open(longpath(path),"rb") as f:raw=f.read()
    if raw[:8]!=b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"Invalid PNG signature: {path}")
    off=8;header=None;chunks=[]
    while off+12<=len(raw):
        size=struct.unpack_from(">I",raw,off)[0]
        tag=raw[off+4:off+8]
        if off+12+size>len(raw):
            raise ValueError(f"Invalid PNG chunk bounds: {path}")
        payload=raw[off+8:off+8+size]
        crc=struct.unpack_from(">I",raw,off+8+size)[0]
        if zlib.crc32(tag+payload)&0xffffffff != crc:
            raise ValueError(f"PNG chunk checksum failed: {path}")
        off+=size+12
        if tag==b"IHDR":
            w,h,depth,kind,compression,method,interlace=struct.unpack(
                ">IIBBBBB",payload)
            if (depth,kind,compression,method,interlace) not in (
                    (8,6,0,0,0),(8,0,0,0,0)):
                raise ValueError(f"Unsupported PNG format: {path}")
            if not (1<=w<=4096 and 1<=h<=4096):
                raise ValueError(f"Invalid source PNG dimension: {path}")
            header=(w,h,kind)
        elif tag==b"IDAT":
            chunks.append(payload)
        elif tag==b"IEND":
            break
    if header is None or not chunks:
        raise ValueError("PNG missing image chunks")
    w,h,kind=header
    bpp=4 if kind==6 else 1
    stride=w*bpp
    pixels=zlib.decompress(b"".join(chunks))
    if len(pixels)!=h*(stride+1):
        raise ValueError(f"PNG deflate length mismatch: {path}")
    rgba=bytearray(w*h*4)
    previous=bytearray(stride)
    pos=0
    for y in range(h):
        mode=pixels[pos];pos+=1
        unfiltered=bytearray(pixels[pos:pos+stride]);pos+=stride
        if mode==1: # Sub
            for i in range(bpp,stride):
                unfiltered[i]=(unfiltered[i]+unfiltered[i-bpp])&255
        elif mode==2: # Up
            for i in range(stride):
                unfiltered[i]=(unfiltered[i]+previous[i])&255
        elif mode==3: # Average
            for i in range(stride):
                a=unfiltered[i-bpp] if i>=bpp else 0
                unfiltered[i]=(unfiltered[i]+(a+previous[i])//2)&255
        elif mode==4: # Paeth
            for i in range(stride):
                a=unfiltered[i-bpp] if i>=bpp else 0
                b=previous[i]
                c=previous[i-bpp] if i>=bpp else 0
                pa=abs(b-c);pb=abs(a-c);pc=abs(a+b-2*c)
                predictor=a if pa<=pb and pa<=pc else b if pb<=pc else c
                unfiltered[i]=(unfiltered[i]+predictor)&255
        elif mode!=0:
            raise ValueError(f"Unknown PNG filter type {mode}: {path}")
        if bpp==4:
            rgba[y*w*4:(y+1)*w*4]=unfiltered
        else:
            for x,v in enumerate(unfiltered):
                i=(y*w+x)*4
                rgba[i:i+4]=bytes((v,v,v,255))
        previous=unfiltered
    return w,h,bytes(rgba)

def pack_ytd(sources):
    """sources: iterable of (unique_ascii_entry_name, PNG, is_linear)."""
    sources=list(sources)
    if not sources or len(sources)>100000:
        raise ValueError("Empty or oversized original texture dictionary")
    decoded=[]
    names=bytearray()
    for name,file,linear in sources:
        if not name.isascii() or not name or len(name)>250:
            raise ValueError("Invalid source texture entry alias")
        w,h,rgba=png_rgba(file)
        decoded.append((name,w,h,rgba,linear,len(names)))
        names.extend(name.encode("ascii"))
    if len({x[0] for x in decoded})!=len(decoded):
        raise ValueError("Texture dictionary aliases must be unique")
    count=len(decoded)
    entries_off=64
    mips_off=entries_off+64*count
    names_off=mips_off+32*count
    index_size=names_off+len(names)
    payload_off=64+index_size
    body=bytearray(payload_off+sum(len(d[3]) for d in decoded))
    body[:4]=b"NETD"
    struct.pack_into("<IIIQQQQ",body,4,2,64,count,64,index_size,payload_off,
                     len(body)-payload_off)
    ix=64
    body[ix:ix+4]=b"NTDX"
    struct.pack_into("<HHIIIIII",body,ix+4,1,64,32,count,count,
                     entries_off,mips_off,names_off)
    struct.pack_into("<I",body,ix+32,len(names))
    base=0
    for i,(name,w,h,pixels,linear,nameoffset) in enumerate(decoded):
        e=ix+entries_off+i*64
        color_space=1 if linear else 2
        struct.pack_into("<QQQIHHIIIII",body,e,0,base,len(pixels),nameoffset,
                         len(name),1,w,h,i,1,color_space)
        m=ix+mips_off+i*32
        struct.pack_into("<QQIIII",body,m,base,len(pixels),w,h,0,0)
        body[payload_off+base:payload_off+base+len(pixels)]=pixels
        base+=len(pixels)
    body[ix+names_off:ix+names_off+len(names)]=names
    compressed=zlib.compressobj(7,wbits=-15)
    payload=compressed.compress(body)+compressed.flush()
    header=bytearray(128)
    header[:4]=b"NEF8"
    struct.pack_into("<6H",header,4,1,128,1,1,1,0)
    struct.pack_into("<6Q",header,16,128,len(payload),len(body),count,0,0)
    header[64:96]=blake3(body).digest()
    struct.pack_into("<Q",header,112,1)
    return bytes(header)+payload

if __name__=="__main__":
    import argparse
    ap=argparse.ArgumentParser()
    ap.add_argument("png")
    args=ap.parse_args()
    w,h,rgba=png_rgba(args.png)
    print(f"decoded {w}x{h} RGBA8, {len(rgba)} bytes")

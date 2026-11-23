#!/usr/bin/env python3
"""Read-only inspection and opt-in, targeted local extraction of TLOU2 PC PSARC/DSAR.

No modification to any game archive; never packages private source assets.
Uses installed liblz4.dll to decode the outer DSAR, then Sony PSAR/zlib
metadata to read only the matching named file, not a full 20GB archive.
"""
from __future__ import annotations
import argparse
import bisect
import ctypes
import hashlib
from pathlib import Path
import re
import struct
import zlib

CHUNK=struct.Struct("<QQIIB7s")
PSAR_HEAD=struct.Struct(">4sHH4sIIIII")


class DSAR:
    def __init__(self, path: Path, dll: Path):
        self.file=path.open("rb")
        self.path=path
        h=self.file.read(32)
        if len(h)!=32 or h[:4]!=b"DSAR":
            raise ValueError(f"Not a DSAR archive: {path}")
        magic,major,minor,count,first,total,padding=struct.unpack("<4sHHIIQ8s",h)
        if major!=3 or count>800000 or count*32+32>first:
            raise ValueError("Unsupported DSAR structure")
        self.total=total
        entries=self.file.read(count*CHUNK.size)
        self.chunks=list(CHUNK.iter_unpack(entries))
        self.offsets=[c[0] for c in self.chunks]
        self.lib=ctypes.CDLL(str(dll))
        self.lib.LZ4_decompress_safe.argtypes=[
            ctypes.c_void_p,ctypes.c_void_p,ctypes.c_int,ctypes.c_int]
        self.lib.LZ4_decompress_safe.restype=ctypes.c_int
        self.cache={}
    def chunk(self,i):
        if i in self.cache:return self.cache[i]
        offset,coff,usize,csize,flag,pad=self.chunks[i]
        if usize>2*1024*1024 or csize>2*1024*1024 or coff+csize>self.path.stat().st_size:
            raise ValueError("DSAR invalid chunk bounds")
        if flag==254: data=b"\0"*usize
        else:
            self.file.seek(coff)
            src=self.file.read(csize)
            if len(src)!=csize:raise EOFError("DSAR truncated")
            if flag==0: data=src
            elif flag==3:
                out=ctypes.create_string_buffer(usize)
                n=self.lib.LZ4_decompress_safe(src,out,len(src),usize)
                if n!=usize:raise ValueError(f"DSAR LZ4 invalid chunk {i}: {n}")
                data=out.raw
            else:raise ValueError(f"DSAR unsupported compression flag {flag}")
        if len(data)!=usize:raise ValueError("DSAR chunk size mismatch")
        self.cache.clear() # bounded memory, sparse read
        self.cache[i]=data
        return data
    def read(self,offset,size):
        if offset<0 or size<0 or offset+size>self.total:
            raise ValueError("DSAR logical read out of bounds")
        buf=bytearray()
        end=offset+size
        while offset<end:
            i=bisect.bisect_right(self.offsets,offset)-1
            if i<0:raise ValueError("DSAR chunk offset missing")
            entry=self.chunks[i]
            start=offset-entry[0]
            if start>=entry[2]:raise ValueError("DSAR chunk gap")
            take=min(end-offset,entry[2]-start)
            buf.extend(self.chunk(i)[start:start+take])
            offset+=take
        return bytes(buf)
    def close(self):self.file.close()


class PSAR:
    def __init__(self, archive:DSAR):
        self.archive=archive
        h=archive.read(0,32)
        magic,maj,min_,codec,toc,entry_size,count,block,flags=PSAR_HEAD.unpack(h)
        if (magic!=b"PSAR" or codec not in (b"zlib",b"oodl") or
            count>2000000 or entry_size!=30 or toc<32+count*30 or
            toc>100*1024*1024 or block not in (65536,262144)):
            raise ValueError("Unsupported embedded PSAR directory")
        self.codec=codec
        self.block=block
        table=archive.read(32,toc-32)
        self.records={}
        self.entries=[]
        for i in range(count):
            r=table[i*30:i*30+30]
            entry=(r[:16],int.from_bytes(r[16:20],"big"),
                   int.from_bytes(r[20:25],"big"),
                   int.from_bytes(r[25:30],"big"))
            self.entries.append(entry)
            self.records[entry[0]]=entry
        tail=table[count*30:]
        if len(tail)%2:raise ValueError("Unknown PSAR zsize width")
        self.zsizes=struct.unpack(f">{len(tail)//2}H",tail)
        names=self.read_entry(self.entries[0],max_size=12*1024*1024)
        self.names=[n.decode("utf8",errors="replace") for n in
                    names.split(b"\0") if n]
        self.names_map={}
        for path in self.names:
            for alias in (path,path.lower()):
                digest=hashlib.md5(alias.encode("utf8")).digest()
                if digest in self.records:
                    self.names_map[path]=self.records[digest]
                    break
    def read_entry(self,entry,max_size=64*1024*1024):
        digest,zidx,uncompressed,offset=entry
        if uncompressed>max_size:raise ValueError("Refusing oversized entry")
        count=(uncompressed+self.block-1)//self.block
        result=bytearray()
        for i in range(count):
            unpack=min(uncompressed-len(result),self.block)
            compressed=self.zsizes[zidx+i]
            read_size=compressed or unpack
            data=self.archive.read(offset,read_size)
            offset+=read_size
            if compressed and compressed!=unpack:
                if self.codec==b"zlib":
                    try:payload=zlib.decompress(data)
                    except zlib.error:
                        # Some archives use raw deflate.
                        payload=zlib.decompress(data,-15)
                else:raise RuntimeError("Oodle PSAR codec requires a supported decoder")
            else:payload=data
            if len(payload)!=unpack:
                raise ValueError("PSAR entry decompression size mismatch")
            result.extend(payload)
        return bytes(result)
    def matches(self,pattern):
        return [name for name in self.names if re.search(pattern,name,re.I)]


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--game",type=Path,default=Path(r"C:\Games\The Last of Us Part II Remastered"))
    parser.add_argument("--archive",default="sp-common.psarc")
    parser.add_argument("--pattern",default=r"anim.*(?:abby|gun|weapon)|player-gun")
    parser.add_argument("--extract",help="Exact PSARC path to extract")
    parser.add_argument("--output",type=Path,help="Private, gitignored output directory")
    parser.add_argument("--liblz4",type=Path,default=Path(r"C:\msys64\mingw64\bin\liblz4.dll"))
    args=parser.parse_args()
    src=args.game/"build"/"pc"/"main"/args.archive
    with_file=DSAR(src,args.liblz4)
    try:
        archive=PSAR(with_file)
        print("ARCHIVE",src.name,"codec",archive.codec.decode(),
              "entries",len(archive.entries),"filenames",len(archive.names))
        matched=archive.matches(args.pattern)
        print("MATCHES",len(matched))
        for name in matched[:90]:print(" ",name)
        if args.extract:
            if args.output is None:parser.error("--extract needs --output")
            if args.extract not in archive.names_map:
                raise ValueError("Requested name missing from PSAR index")
            data=archive.read_entry(archive.names_map[args.extract])
            dest=args.output/Path(args.extract).name
            if dest.exists():raise FileExistsError("Refusing to overwrite "+str(dest))
            dest.parent.mkdir(parents=True,exist_ok=True)
            dest.write_bytes(data)
            print("EXTRACTED",dest,"bytes",len(data),"sha256",hashlib.sha256(data).hexdigest())
    finally:with_file.close()


if __name__=="__main__":main()

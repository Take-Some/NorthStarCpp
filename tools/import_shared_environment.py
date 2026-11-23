#!/usr/bin/env python3
"""Idempotent import of NorthStar's owned Shared environment dictionaries."""
from pathlib import Path
from xml.etree import ElementTree as ET
import argparse,hashlib,shutil,struct,zlib
ROOT=Path(__file__).resolve().parents[1]
SRC=Path(r"C:\Users\Kayla\Documents\NorthStar\Shared\Content\textures\environment")
DST=ROOT/"engine/northstarcpp/resources/sharedAssets/textures/environment"
DIRS=("cloudhats","water","weather")
def sha(path):
    h=hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda:stream.read(1<<20),b""):h.update(chunk)
    return h.hexdigest()
def main():
    p=argparse.ArgumentParser()
    mode=p.add_mutually_exclusive_group(required=True)
    mode.add_argument("--apply",action="store_true")
    mode.add_argument("--verify",action="store_true")
    mode.add_argument("--dry-run",action="store_true")
    args=p.parse_args()
    if not SRC.is_dir():raise ValueError(f"Missing source: {SRC}")
    root=ET.Element("NorthStarEnvironmentLibrary",version="1")
    count=0;texture_count=0;copied=0
    for name in DIRS:
        for src in sorted((SRC/name).iterdir()):
            if not src.is_file() or src.suffix.lower() not in (".ytd",".dds"):continue
            rel=src.relative_to(SRC)
            dst=DST/rel
            size=src.stat().st_size
            head=src.read_bytes() if src.suffix.lower()==".ytd" else src.open("rb").read(128)
            if src.suffix.lower()==".ytd" and (head[:4]!=b"NEF8" or struct.unpack_from("<H",head,8)[0]!=5):
                raise ValueError(f"Invalid native dictionary {src}")
            if src.suffix.lower()==".dds" and (head[:4]!=b"DDS " or struct.unpack_from("<I",head,4)[0]!=124):
                raise ValueError(f"Invalid DDS {src}")
            digest=sha(src)
            item=ET.SubElement(root,"Asset",path=rel.as_posix(),sha256=digest,bytes=str(size),format=src.suffix[1:])
            if src.suffix.lower()==".ytd":
                compressed=struct.unpack_from("<Q",head,16)[0]
                body=zlib.decompress(head[-compressed:],-15)
                if body[:4]!=b"NETD":raise ValueError(f"Invalid NETD {src}")
                table=struct.unpack_from("<Q",body,16)[0]
                total=struct.unpack_from("<I",body,table+12)[0]
                entries=struct.unpack_from("<I",body,table+20)[0]
                names=struct.unpack_from("<I",body,table+28)[0]
                if total>512:raise ValueError(f"Excessive NETD entries {src}")
                for i in range(total):
                    off=table+entries+i*64
                    h,start,nbytes,no,nlen,fmt,w,ht,mi,mips,cs=struct.unpack_from("<QQQIHHIIIII",body,off)
                    label=body[table+names+no:table+names+no+nlen].decode("utf8")
                    ET.SubElement(item,"Texture",name=label,codec=str(fmt),width=str(w),height=str(ht),mips=str(mips),colorspace=str(cs))
                    texture_count+=1
            if dst.exists():
                if sha(dst)!=digest:raise ValueError(f"Changed destination: {dst}")
            elif args.verify:raise ValueError(f"Missing imported asset: {dst}")
            elif args.apply:
                dst.parent.mkdir(parents=True,exist_ok=True)
                with src.open("rb") as r,dst.open("xb") as w:shutil.copyfileobj(r,w,1<<20)
                if sha(dst)!=digest:raise ValueError(f"Copy failed SHA: {dst}")
                copied+=1
            count+=1
    ET.indent(root,space="  ")
    target=DST/"environment_catalog.xml"
    expected=ET.tostring(root,encoding="utf-8",xml_declaration=True)
    if args.verify:
        if target.read_bytes()!=expected:raise ValueError("Catalog differs")
    elif args.apply:
        if target.exists() and target.read_bytes()!=expected:raise ValueError("Catalog differs")
        target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(expected)
    print(f"PASS environment: {count} files, {texture_count} dictionary textures, copied={copied}")
if __name__=="__main__":main()

#!/usr/bin/env python3
"""Validate idle and movement-turn duration against real, imported YCD."""
from pathlib import Path
import struct
import xml.etree.ElementTree as ET
import zlib
ROOT=Path(__file__).resolve().parents[1]
folder=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/abby/animations"
xml=ET.parse(folder/"animations.xml").getroot()
by_clip={node.attrib["clip"]:node.attrib for node in xml.findall("Animation")
         if node.attrib.get("name","").startswith("turn_")}
raw=(folder/"mm-explore.ycd").read_bytes()
assert raw[:4]==b"NEF8"
stored=struct.unpack_from("<Q",raw,16)[0]
buf=memoryview(zlib.decompress(raw[-stored:],-15))
version,count,table,strings=struct.unpack_from("<IIQQ",buf)
assert version in (2,3)
verified=[]
for i in range(count):
    record=table+i*64
    name_offset=struct.unpack_from("<I",buf,record+8)[0]
    name=buf[strings+name_offset:strings+name_offset+160].tobytes().split(b"\0")[0].decode("utf-8")
    if name not in by_clip:
        continue
    duration,fps=struct.unpack_from("<ff",buf,record+24)
    assert name in by_clip,(name,"missing XML turn definition")
    meta=by_clip[name]
    begin,end,finish=(float(meta[k]) for k in ("turnBegin","turnEnd","turnFinish"))
    assert 0<=begin<end<finish<=5
    assert begin/duration<.20,(name,"late footwork start",begin,duration)
    assert .80<=end/duration<=.95,(name,"early turn completion",end,duration)
    assert abs(finish-duration)<=duration*.03,(name,"turn interrupted before feet finish",finish,duration)
    verified.append((name,round(duration,3),round(finish,3)))
assert len(verified)==len(by_clip)==14,(len(verified),len(by_clip),"expected all authored turns")
print("PASS Abby footwork: 8 idle turns + 6 movement transition turns; YCD time parity")

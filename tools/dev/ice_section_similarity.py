"""Inspect shared and varying ICE ranges: identify constant track metadata.
Read-only. This is *not* yet quaternion decompression.
"""
from __future__ import annotations
import json,struct,hashlib,collections
from pathlib import Path
base=Path("out/tlou2_native/ice_animations")
records={x["name"]:x for x in json.loads((base/"manifest.json").read_text("utf8"))["clips"]}
names=["ellie-mm-explore-idle","ellie-mm-explore-walk-loop-fw","ellie-mm-explore-run-loop-fw","ellie-mm-explore-sprint-loop-fw"]
blobs={name:(base/records[name]["filename"]).read_bytes() for name in names}
for name,b in blobs.items():
    print(name,len(b),"frames",struct.unpack_from("<H",b,14)[0])
blocks=[(0x0,0x30,"header"),(0x30,0xa0,"clip_channel_headers"),
        (0xa0,0x120,"flags"),(0x120,0x170,"descriptors"),
        (0x170,0x3d0,"track_index_table"),(0x3d0,0x410,"dictionary_1"),
        (0x410,0x440,"dictionary_2"),(0x440,0x480,"dictionary_3"),
        (0x480,0x520,"dictionary_4"),(0x520,0x560,"compressed_early"),
        (0x560,0x700,"compressed_group")]
for start,end,label in blocks:
    samples=[b[start:end] for b in blobs.values()]
    matches=sum(all(s[i]==samples[0][i] for s in samples[1:]) for i in range(min(map(len,samples))))
    total=min(map(len,samples))
    print(label,hex(start),hex(end),"same",matches,"of",total,
          "prefix",samples[0][:32].hex(" ",4))
# Locate 16-byte interval sequences identical in 4 buffers, near start.
for stride in (16,32,48):
    regions=[]
    start=None
    length=min(map(len,blobs.values()))
    for offset in range(0,min(length,2500)-stride+1,stride):
        common=len({b[offset:offset+stride] for b in blobs.values()})==1
        if common and start is None:start=offset
        if not common and start is not None:
            if offset-start>=stride*3:regions.append((start,offset))
            start=None
    if start is not None:regions.append((start,(length//stride)*stride))
    print("shared_blocks",stride,regions)

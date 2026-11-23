"""Survey original RAWCHANNELS encoding sizes from local source PAKs."""
from __future__ import annotations
from pathlib import Path
from collections import Counter,defaultdict
import struct
from tools.native_pak import NaughtyDogPak
from tools.dev.audit_native_ice_rawchannel_coverage import ARCHIVES,BASE
rows=defaultdict(list)
for rel in ARCHIVES:
    pak=NaughtyDogPak(BASE/rel)
    for e in pak.typed("ANIM"):
        try:
            h=pak.pointer(e["offset"]+64)
            n=pak.u32(h)
            if not (1<=n<=256):continue
            ptrs=pak.pointer(h+16)
            for i in range(n):
                at=pak.pointer(ptrs+i*8)
                frames,fmt=pak.unpack("<HH",at)
                first=pak.pointer(at+8)
                nextat=pak.pointer(ptrs+(i+1)*8) if i+1<n else None
                span=nextat-first if nextat else -1
                if fmt not in (0xe2,):
                    rows[fmt].append((frames,span,rel,e["name"],pak.data[first:first+42].hex(" ",4)))
        except (ValueError,IndexError):continue
for fmt,entries in sorted(rows.items(),key=lambda t:-len(t[1])):
    bounds=[(frames,span) for frames,span,*_ in entries if span>0]
    ratios=Counter((round((span-6)/frames,2) if frames else 0) for frames,span in bounds)
    print("FORMAT",hex(fmt),"occurrences",len(entries),"bounded",len(bounds),
          "top_stride",(ratios.most_common(8)))
    for frame,span,bank,name,raw in entries[:2]:
        print("   ",name[:45],"frames",frame,"span",span,
              "qtc",raw[:88])

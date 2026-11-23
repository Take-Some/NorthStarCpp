"""Check original fixed-Q/dynamic-Q float32 masks and possible scales."""
from __future__ import annotations
from pathlib import Path
from collections import defaultdict
import math
from tools.native_pak import NaughtyDogPak
from tools.dev.audit_native_ice_rawchannel_coverage import BASE,ARCHIVES
formats=(0x01e2,0x01ea,0x00ea,0x00e3,0x00eb,0x01fa)
rows=defaultdict(list)
for rel in ARCHIVES:
 pak=NaughtyDogPak(BASE/rel)
 for entry in pak.typed("ANIM"):
  try:
   raw=pak.pointer(entry["offset"]+64)
   count=pak.u32(raw)
   if count not in range(1,128):continue
   groups=pak.pointer(raw+16)
   for g in range(count):
    head=pak.pointer(groups+8*g)
    frame,mask=pak.unpack("<HH",head)
    if mask not in formats:continue
    start=pak.pointer(head+8)
    typecode="f" if mask>=0x0100 else "e"
    all0=pak.unpack("<10"+typecode,start)
    qerr=abs(math.sqrt(sum(v*v for v in all0[:4]))-1)
    sc=all0[7:]
    nextgroup=(pak.pointer(groups+8*(g+1))
               if g+1<count else None)
    available=(nextgroup-start if nextgroup else None)
    stride=(round((available-(40 if mask>=256 else 20))/max(1,frame-1),3)
            if available else None)
    rows[mask].append((frame,qerr,sc,stride,entry["name"],all0[:7]))
  except (ValueError,IndexError,OverflowError):continue
for mask in formats:
 samples=rows.get(mask,[])
 print("MASK",hex(mask),"TRACKS",len(samples))
 if not samples:continue
 normalized=sum(r[1]<0.015 for r in samples)
 allsc=sum(all(0.95<v<1.05 for v in r[2]) for r in samples)
 print("NORM_FIRST_QUAT",normalized,"/",len(samples),"SCALE_UNIT",allsc)
 for row in samples[:5]:
  print(" ",row[4][:47],"frames",row[0],"qerror",round(row[1],5),
        "S",tuple(round(v,4) for v in row[2]),
        "effective_stride",row[3],"QT",tuple(round(v,3) for v in row[5]))

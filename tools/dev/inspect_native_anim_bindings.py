"""Probe ANIM / RAWCHANNELS source pointers and original joint binding data."""
from __future__ import annotations
from pathlib import Path
import sys,struct,collections,json
sys.path.insert(0,"tools")
from native_pak import NaughtyDogPak

PAKS=[
  ("ellie",Path("out/tlou2_native/extracted/sp-common/anim-ellie-player-mm-explore.pak"),("ellie-mm-explore-idle","ellie-mm-explore-walk-loop-fw")),
  ("isaac",Path("out/tlou2_native/extracted/world-forward-base/anim-fob-finding-isaac.pak"),("fob-finding-isaac-isaac-torture-idle--male",))]
for slug,path,names in PAKS:
 pak=NaughtyDogPak(path)
 entries={x["name"]:x for x in pak.typed("ANIM")}
 print("\nPAK",slug,path,"bytes",len(pak.data),"ANIM",len(entries),
       "RAWCHANNELS",len(pak.typed("ANIM_RAWCHANNELS")))
 for name in names:
  o=entries[name]["offset"]
  print("\n",name,"ANIM OFFSET",hex(o))
  for i in range(0,160,16):
   p=o+i
   data=pak.data[p:p+16]
   flags=["@+%x"%j for j in range(i,i+16,8) if p+j-i in pak.fixups]
   print(f"ANIM +{i:02x}",data.hex(" ",4),"ptrs",flags)
  for field in range(48,120,8):
   p=o+field
   if p in pak.fixups:
    try:
     dest=pak.pointer(p)
     print(" ANIM FIELD",hex(field),"->",hex(dest),"source:",
           pak.data[dest:dest+48].hex(" ",4))
    except Exception as e:
     print(" ANIM FIELD",hex(field),"error",str(e))
  raw=pak.pointer(o+64)
  count=struct.unpack_from("<I",pak.data,raw)[0]
  print("\n RAW at",hex(raw),"count",count,"page",hex(pak.pages[entries[name]["page"]][0]))
  for i in range(0,160,16):
   p=raw+i
   print(f" RAW +{i:02x}",pak.data[p:p+16].hex(" ",4),
        "fixups",[hex(off-raw) for off in range(p,p+16,8) if off in pak.fixups])
  ptrs=[]
  for field in range(0,144,8):
   p=raw+field
   if p in pak.fixups:
    d=pak.pointer(p)
    ptrs.append((field,d))
    print(" RAW PTR+",hex(field),"->",hex(d),
          pak.data[d:d+48].hex(" ",4))
  print(" POINTERS",ptrs)

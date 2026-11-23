"""Explore nested ICE descriptor tables without claiming to decode poses."""
from __future__ import annotations
from pathlib import Path
import sys,json,struct
sys.path.insert(0,"tools")
from native_ice_header import parse_header
base=Path("out/tlou2_native")
groups={"ice_animations":["ellie-mm-explore-idle","ellie-mm-explore-walk-loop-fw","ellie-mm-explore-run-loop-fw","ellie-mm-explore-sprint-loop-fw"],
        "ice_isaac":["fob-finding-isaac-isaac-torture-idle--male"]}
for group,chosen in groups.items():
 root=base/group
 entries={x["name"]:x for x in json.loads((root/"manifest.json").read_text("utf8"))["clips"]}
 for name in chosen:
  b=(root/entries[name]["filename"]).read_bytes()
  h=parse_header(b)
  table_off=struct.unpack_from("<I",b,0x30)[0]
  tail=h["section_table_offset"]
  print(f"\n{name} ver={h['codec_version']} len={len(b)} frames={h['frame_count']} descriptor_offset={table_off:#x} tail={tail:#x}")
  print("TAIL",b[tail:].hex(" ",4))
  print("header 0x30.."+hex(table_off),b[0x30:table_off].hex(" ",16)[:400])
  descriptors=[]
  for off in range(table_off,min(table_off+0xa0,tail),8):
   x,y,z,v=struct.unpack_from("<4H",b,off)
   if x==y==z==v==0:break
   descriptors.append((off,x,y,z,v,off+v,table_off+v))
  for d in descriptors:
   print("DESCRIPTOR @%04x format=%04x count=%d flags=%04x data_rel=%04x data_abs_current=%04x data_abs_table=%04x"%d)
  for index,d in enumerate(descriptors):
   _,fmt,count,flags,offset,abs1,abs2=d
   # What does a 4-byte and 2-byte interpretation look like at offset relative table?
   print(" PAYLOAD",index,"at",hex(abs2),b[abs2:abs2+48].hex(" ",4))

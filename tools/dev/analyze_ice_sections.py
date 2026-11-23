"""Binary structural research: print ICE header, offsets and sampled sections."""
from pathlib import Path
import json,struct,sys,collections
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/"tools"))
from native_ice_header import parse_header
GROUPS=[
("ice_animations",["ellie-mm-explore-idle","ellie-mm-explore-walk-loop-fw","ellie-mm-explore-run-loop-fw"]),
("ice_isaac",["fob-finding-isaac-isaac-torture-idle--male"])]
for group,names in GROUPS:
 root=ROOT/"out/tlou2_native"/group
 records=json.loads((root/"manifest.json").read_text("utf8"))["clips"]
 for name in names:
  record=next((r for r in records if r["name"]==name),None)
  if record is None: print("MISSING",name);continue
  src=(root/record["filename"]).read_bytes()
  meta=parse_header(src)
  print("\nCLIP",name,"BYTES",len(src),"META",meta,flush=True)
  for off in range(0,min(len(src),384),16):
   data=src[off:off+16]
   print(f"{off:04x} {data.hex(' '):47} u32={list(struct.unpack_from('<4I',data,0)) if len(data)==16 else '-'}",flush=True)

"""Correlate decoded source raw joint q/t to actual local YMT bind skeleton."""
from __future__ import annotations
import sys,struct,math
from pathlib import Path
sys.path.insert(0,"tools")
from native_pak import NaughtyDogPak
from tools.dev.retarget_nightcity_npc_ycd import skeleton
source=NaughtyDogPak(Path("out/tlou2_native/extracted/sp-common/anim-ellie-player-mm-explore.pak"))
entries={x["name"]:x for x in source.typed("ANIM")}
rig=skeleton("ellie")
by_name={x[0]:i for i,x in enumerate(rig)}
for clip in ("ellie-mm-explore-idle","ellie-mm-explore-walk-loop-fw","ellie-mm-explore-run-loop-fw"):
 o=entries[clip]["offset"]
 raw=source.pointer(o+64)
 ids=source.pointer(raw+8)
 ptrs=source.pointer(raw+16)
 count=source.u32(raw)
 print("\nSOURCE",clip,"channels",count)
 for i in range(count):
  g=source.pointer(ptrs+8*i)
  frames,flags=source.unpack("<HH",g)
  if flags!=0xe2:continue
  start=source.pointer(g+8)
  quat=source.unpack("<4e",start)
  trans=source.unpack("<3e",start+8)
  group_hash=source.u64(ids+8*i)
  scores=[]
  for j,(name,p,q,scale) in enumerate(rig):
   poserr=math.dist(p,trans)
   cos=abs(sum(a*b for a,b in zip(q,quat)))
   qnorm=math.sqrt(sum(x*x for x in quat))*math.sqrt(sum(x*x for x in q))
   cos=min(1.,cos/qnorm) if qnorm>1e-8 else 0.
   angle=math.degrees(2*math.acos(cos))
   scores.append((round(poserr,4)+angle*0.003,round(poserr,4),round(angle,1),name,j))
  print("channel",hex(group_hash),"q",tuple(round(x,3) for x in quat),
        "t",tuple(round(x,3) for x in trans))
  for score,pe,angle,n,j in sorted(scores)[:7]:
   print("  ",n,j,"pos_error",pe,"rotation_delta_deg",angle,"combined",round(score,3))

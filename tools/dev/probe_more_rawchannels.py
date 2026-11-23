"""Bounded evidence survey for additional original channel encodings.
This is diagnostic only: never labels a mode decoded based on stride alone.
"""
from __future__ import annotations
from collections import defaultdict,Counter
import math,struct
from tools.native_pak import NaughtyDogPak
from tools.dev.audit_native_ice_rawchannel_coverage import ARCHIVES,BASE
modes={0x00e3:("e",True,False),0x00f6:("e",True,False),
       0x00eb:("e",False,True),0x00f3:("e",False,True),
       0x01f6:("f",True,False),0x01f2:("f",True,True)}
data=defaultdict(lambda:Counter())
preview=defaultdict(list)
for bank in ARCHIVES:
 pak=NaughtyDogPak(BASE/bank)
 for entry in pak.typed("ANIM"):
  try:
   raw=pak.pointer(entry["offset"]+64)
   count=pak.u32(raw)
   if not 1<=count<=64:continue
   ptrs=pak.pointer(raw+16)
   for j in range(count):
    group=pak.pointer(ptrs+j*8)
    frames,fmt=pak.unpack("<HH",group)
    if fmt not in modes or not 1<=frames<=600:continue
    kind,dynq,dynt=modes[fmt];width=2 if kind=="e" else 4
    pos=pak.pointer(group+8)
    n=10*width+(frames-1)*width*(4*dynq+3*dynt)
    nxt=pak.pointer(ptrs+(j+1)*8) if j+1<count else None
    if pos+n>len(pak.data) or (nxt and pos+n>nxt):
     data[fmt]["outside"]+=1;continue
    Q0=pak.unpack("<4"+kind,pos)
    M0=abs(1-math.sqrt(sum(x*x for x in Q0)))
    norms=[]
    vels=[]
    good=True
    last=None
    for k in range(frames):
     offset=pos+(10*width if k else 0)+(k-1)*width*(4*dynq+3*dynt) if k else pos
     if k:
      if dynq:quat=pak.unpack("<4"+kind,offset);offset+=4*width
      else:quat=Q0
      if dynt:trans=pak.unpack("<3"+kind,offset)
      else:trans=pak.unpack("<3"+kind,pos+4*width)
     else:
      quat=Q0;trans=pak.unpack("<3"+kind,pos+4*width)
     if not all(math.isfinite(x) for x in (*quat,*trans)):good=False;break
     norms.append(abs(1-math.sqrt(sum(x*x for x in quat))))
     if last: vels.append(math.dist(trans,last))
     last=trans
    if not good:data[fmt]["nonfinite"]+=1;continue
    data[fmt]["candidates"]+=1
    if max(norms)<.015:data[fmt]["unit_all_frames"]+=1
    if max(norms)<.002:data[fmt]["very_unit"]+=1
    if vels and max(vels)<1:data[fmt]["smooth_translation"]+=1
    if len(preview[fmt])<3:
     preview[fmt].append((entry["name"],frames,round(max(norms),5),
                          round(max(vels or [0]),4),n,
                          nxt-pos if nxt else None))
  except (ValueError,struct.error,IndexError,OverflowError):
   data[fmt]["exception"]+=1
for fmt in modes:
 print(hex(fmt),dict(data[fmt]),'examples',preview[fmt])

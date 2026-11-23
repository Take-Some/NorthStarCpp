#!/usr/bin/env python3
"""Quantitative pose QA: YMT-FK footprint, contact sliding, knee pose, loops."""
from __future__ import annotations
from pathlib import Path
import sys,struct,math,statistics,xml.etree.ElementTree as ET
from tools.dev.retarget_nightcity_npc_ycd import skeleton,unpack,SHARED

def qmul(a,b):
 x,y,z,w=a;X,Y,Z,W=b
 return (w*X+x*W+y*Z-z*Y,w*Y-x*Z+y*W+z*X,w*Z+x*Y-y*X+z*W,w*W-x*X-y*Y-z*Z)
def qrotate(q,v):
 x,y,z,w=q
 # v + 2*w*(qxyz cross v) + 2*(qxyz cross (qxyz cross v))
 a=(y*v[2]-z*v[1],z*v[0]-x*v[2],x*v[1]-y*v[0])
 b=(y*a[2]-z*a[1],z*a[0]-x*a[2],x*a[1]-y*a[0])
 return tuple(v[i]+2*w*a[i]+2*b[i] for i in range(3))
def qa(slug,clip):
 doc=ET.fromstring(unpack(SHARED/slug/"models"/(slug+".ymt")))
 js=doc.findall("./Skeleton/Joint")
 entries=skeleton(slug)
 parents=[int(j.get("parent_index",-1)) for j in js]
 assert len(js)==len(entries)
 maps={j[0]:i for i,j in enumerate(entries)}
 data=unpack(SHARED/slug/"animations"/(clip+".ycd"))
 _,count,table,strings,_,payload=struct.unpack_from("<IIQQQQ",data)
 assert count==1
 tracks,frames=struct.unpack_from("<II",data,table+16)
 start,size=struct.unpack_from("<QQ",data,table+40)
 ids=struct.unpack_from("<"+str(tracks)+"I",data,start)
 source={id_:i for i,id_ in enumerate(ids)}
 offset=start+tracks*4
 # all needed ancestors of observed foot endpoints
 observe=("l_knee","r_knee","l_ankle","r_ankle","l_ball","r_ball","l_toe","r_toe","l_elbow","r_elbow","l_wrist","r_wrist","pelvis")
 needed=set()
 for name in observe:
  j=maps[name]
  while j>=0 and j not in needed:
   needed.add(j);j=parents[j]
 order=sorted(needed)
 def read_local(index,frame):
  track=source.get(index)
  if track is None:return entries[index][1],entries[index][2]
  values=struct.unpack_from("<10f",data,offset+(frame*tracks+track)*40)
  return values[:3],values[3:7]
 motion=[]
 for frame in range(frames):
  p,q={},{}
  for index in order:
   lp,lq=read_local(index,frame)
   parent=parents[index]
   if parent<0:
    p[index]=lp;q[index]=lq
   else:
    pp,qq=p[parent],q[parent]
    rotated=qrotate(qq,lp)
    p[index]=tuple(pp[i]+rotated[i] for i in range(3))
    q[index]=qmul(qq,lq)
  motion.append({name:p[maps[name]] for name in observe})
 xs=[]
 for name in ("l_ball","r_ball","l_toe","r_toe"):
  samples=[f[name] for f in motion]
  ys=[s[1] for s in samples]
  xs.append((name,round(min(ys),4),round(max(ys),4),round(max(ys)-min(ys),4),
             round(max(math.dist(a,b) for a,b in zip(samples,samples[1:])),4),
             round(math.dist(samples[0],samples[-1]),4)))
 x0=motion[0]
 report={"slug":slug,"clip":clip,"frames":frames,
   "foot":xs,
   "pelvis_Y_minmax":tuple(round(x,4) for x in (min(f["pelvis"][1] for f in motion),
                                      max(f["pelvis"][1] for f in motion))),
   "knee_separation_min":round(min(math.dist(f["l_knee"],f["r_knee"]) for f in motion),4)}
 return report,motion
if __name__=="__main__":
 for slug in ("ellie","isaac"):
  for clip in ("idle","walk","run","sprint","walk_backward","walk_strafe_left","crouch_idle","jump","fall","land_soft","land_medium","land_hard"):
   report,motion=qa(slug,clip)
   print(f"{slug:5} {clip:18} pelvisY={report['pelvis_Y_minmax']} knee_sep_min={report['knee_separation_min']}")
   print("   "+" ".join(f"{n}:Y[{mi},{ma}]d={d}step={v}seam={seam}" for n,mi,ma,d,v,seam in report["foot"]))

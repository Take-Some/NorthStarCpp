#!/usr/bin/env python3
"""Rig-native procedural humanoid gait with two-bone leg IK and level feet.

Builds from the character's OWN YMT local bind transforms; no imported or
retargeted motion is used. Legs are solved in world space, not with mirrored
local knee-X guesses. Root remains in place for the Jolt CharacterMotor.
"""
from __future__ import annotations
import math
import xml.etree.ElementTree as ET
from tools.dev.retarget_nightcity_npc_ycd import SHARED,skeleton,unpack

TWO_PI=math.tau
def mul(a,b):
 x,y,z,w=a;X,Y,Z,W=b
 return (w*X+x*W+y*Z-z*Y,w*Y-x*Z+y*W+z*X,
         w*Z+x*Y-y*X+z*W,w*W-x*X-y*Y-z*Z)
def unit(q):
 s=math.sqrt(sum(v*v for v in q))
 if s<1e-10:raise ValueError("Degenerate quaternion")
 return tuple(v/s for v in q)
def inv(q):
 x,y,z,w=unit(q)
 return (-x,-y,-z,w)
def rotate(q,v):
 x,y,z,w=q
 cx=(y*v[2]-z*v[1],z*v[0]-x*v[2],x*v[1]-y*v[0])
 cc=(y*cx[2]-z*cx[1],z*cx[0]-x*cx[2],x*cx[1]-y*cx[0])
 return tuple(v[i]+2*(w*cx[i]+cc[i]) for i in range(3))
def add(a,b):return tuple(a[i]+b[i] for i in range(3))
def sub(a,b):return tuple(a[i]-b[i] for i in range(3))
def dot(a,b):return sum(a[i]*b[i] for i in range(3))
def length(a):return math.sqrt(dot(a,a))
def scale(a,s):return tuple(x*s for x in a)
def normalized(a):
 n=length(a)
 if n<1e-9:raise ValueError("Zero direction")
 return scale(a,1/n)
def cross(a,b):return (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])
def fromto(before,after):
 a,b=normalized(before),normalized(after)
 d=max(-1.,min(1.,dot(a,b)))
 if d>1-1e-9:return (0.,0.,0.,1.)
 if d<-(1-1e-9):
  side=cross(a,(1.,0.,0.))
  if length(side)<1e-5:side=cross(a,(0.,0.,1.))
  axis=normalized(side)
  return (*axis,0.)
 axis=cross(a,b)
 return unit((*axis,1+d))
def euler(x=0.,y=0.,z=0.):
 cx,sx=math.cos(x/2),math.sin(x/2)
 cy,sy=math.cos(y/2),math.sin(y/2)
 cz,sz=math.cos(z/2),math.sin(z/2)
 return (sx*cy*cz-cx*sy*sz,cx*sy*cz+sx*cy*sz,
         cx*cy*sz-sx*sy*cz,cx*cy*cz+sx*sy*sz)
def clamp(v,lo,hi):return max(lo,min(hi,v))

class Rig:
 def __init__(self,slug):
  self.slug=slug
  self.joints=skeleton(slug)
  file=SHARED/slug/"models"/(slug+".ymt")
  doc=ET.fromstring(unpack(file))
  nodes=doc.findall("./Skeleton/Joint")
  self.parent=tuple(int(x.get("parent_index")) for x in nodes)
  self.index={x[0]:i for i,x in enumerate(self.joints)}
  if len(nodes)!=len(self.joints) or len(set(self.index))!=len(nodes):
   raise ValueError("Invalid native rig")
  self.local_pos=[x[1] for x in self.joints]
  self.local_rot=[unit(x[2]) for x in self.joints]
  self.rest_pos,self.rest_rot=self.fk({},True)
  for side in ("l","r"):
   hip=self.index[side+"_upper_leg"]
   knee=self.index[side+"_knee"]
   ankle=self.index[side+"_ankle"]
   if self.parent[knee]!=hip or self.parent[ankle]!=knee:
    raise ValueError("Unsupported leg joint hierarchy")
 def fk(self,edits,all_joints=False,required=None):
  if all_joints:
   order=range(len(self.joints))
  else:
   needed=set()
   for key in required:
    i=self.index[key] if isinstance(key,str) else key
    while i>=0 and i not in needed:
     needed.add(i);i=self.parent[i]
   order=sorted(needed)
  P={};Q={}
  for i in order:
   bp,bq=self.local_pos[i],self.local_rot[i]
   dp,dq=edits.get(self.joints[i][0],((0.,0.,0.),(0.,0.,0.,1.)))
   lp=add(bp,dp)
   lq=unit(mul(bq,dq))
   p=self.parent[i]
   if p<0:
    P[i],Q[i]=lp,lq
   else:
    P[i]=add(P[p],rotate(Q[p],lp))
    Q[i]=unit(mul(Q[p],lq))
  return P,Q
 def solve_leg(self,edits,side,goal):
  hip,knee,ankle=[self.index[side+"_"+part] for part in ("upper_leg","knee","ankle")]
  pp=self.parent[hip]
  need=(pp,hip,knee,ankle)
  P,Q=self.fk(edits,required=need)
  H=P[hip]
  hip_rot=Q[hip]
  upper=self.local_pos[knee]
  lower=self.local_pos[ankle]
  l1,l2=length(upper),length(lower)
  direction=sub(goal,H)
  d=length(direction)
  # Ensure every target is physically reachable; errors are informative.
  if d>=l1+l2-0.001 or d<=abs(l1-l2)+0.001:
   raise ValueError(f"{self.slug} {side} IK target unreachable d={d:.4f} "
                    f"leg={l1+l2:.4f}; ankle={goal} hip={H}")
  axis=scale(direction,1/d)
  a=(l1*l1-l2*l2+d*d)/(2*d)
  height=math.sqrt(max(0.,l1*l1-a*a))
  # Both knees bend *forward* in WORLD +Z, independent of mirrored YMT axes.
  bend=sub((0.,0.,1.),scale(axis,axis[2]))
  if length(bend)<0.015:bend=sub((0.,1.,0.),scale(axis,axis[1]))
  bend=normalized(bend)
  K=add(H,add(scale(axis,a),scale(bend,height)))
  # World rotations that orient upper and lower segments to desired endpoints.
  qh=unit(mul(fromto(rotate(hip_rot,upper),sub(K,H)),hip_rot))
  qh_local=unit(mul(inv(Q[pp]),qh))
  edits[side+"_upper_leg"]=((0.,0.,0.),unit(mul(inv(self.local_rot[hip]),qh_local)))
  qk0=unit(mul(qh,self.local_rot[knee]))
  qk=unit(mul(fromto(rotate(qk0,lower),sub(goal,K)),qk0))
  qk_local=unit(mul(inv(qh),qk))
  edits[side+"_knee"]=((0.,0.,0.),unit(mul(inv(self.local_rot[knee]),qk_local)))
  # Keep foot orientation in world-space bind reference, independent of knee
  # and hip bend. Sole remains level and toe has correct clearance.
  qa_target=self.rest_rot[ankle]
  qa_local=unit(mul(inv(qk),qa_target))
  edits[side+"_ankle"]=((0.,0.,0.),
                        unit(mul(inv(self.local_rot[ankle]),qa_local)))
  return H,K,goal

def pose(rig,name,frame,frames):
 t=frame/(frames-1)
 phi=TWO_PI*t
 edits={}
 def setp(key,trans=(0.,0.,0.),rot=(0.,0.,0.)):
  edits[key]=(trans,euler(*rot))
 breath=math.sin(phi)
 is_walk=name.startswith(("walk","run","sprint"))
 if is_walk:
  running=name.startswith(("run","sprint"))
  sprint=name=="sprint"
  stride=0.28 if sprint else 0.23 if running else 0.17
  lift=0.130 if sprint else 0.105 if running else 0.060
  dip=0.087 if sprint else 0.077 if running else 0.050
  lean=0.11 if sprint else 0.075 if running else 0.025
  # Vertical travel is local Z in these rigs. Root -90deg about X maps +Z
  # into +Y in scene/world; pelvis translation is below its rest pose.
  sw=math.sin(phi)
  pelvis_vertical=-dip+0.012*(1-math.cos(2*phi))*0.5
  setp("pelvis",(0.008*sw,0.,pelvis_vertical),(0.,0.018*sw,0.))
  setp("spinea",(0.,0.,0.),(lean+0.012*breath,0.,0.))
  setp("spineb",(0.,0.,0.),(-lean*0.45,0.018*sw,0.))
  setp("spinec",(0.,0.,0.),(-lean*0.25,0.,0.))
  setp("heada",(0.,0.,0.),(0.,0.009*sw,0.))
  lateral=-1 if name.endswith("_left") else 1 if name.endswith("_right") else 0
  backward="backward" in name
  for side,offset in (("l",0.),("r",math.pi)):
   swing=math.sin(phi+offset)
   foot_height=lift*max(0.,swing)**2
   foot_rest=rig.rest_pos[rig.index[side+"_ankle"]]
   forward=(-1 if backward else 1)*stride*swing
   sideways=lateral*stride*swing if lateral else 0.
   forward=0.045*swing if lateral else forward
   goal=add(foot_rest,(sideways,foot_height,forward))
   rig.solve_leg(edits,side,goal)
   # Opposite arm to forward leg; swing in the sagittal plane.
   # During running the forearm bends naturally and remains near the body.
   arm_strength=.32 if sprint else .26 if running else .15
   edit_shoulder_world(rig,edits,side,arm_strength*swing)
   flex=(.50 if sprint else .36 if running else .10)
   edit_elbow_world(rig,edits,side,flex+.025*swing)
 elif name=="crouch_idle":
  setp("pelvis",(0.,0.,-0.20+0.003*breath),(0.04,0.,0.))
  setp("spinea",rot=(0.12+0.008*breath,0.,0.))
  setp("spineb",rot=(-0.03,0.,0.))
  for side in ("l","r"):
   rig.solve_leg(edits,side,rig.rest_pos[rig.index[side+"_ankle"]])
   edit_shoulder_world(rig,edits,side,0.03)
   edit_elbow_world(rig,edits,side,0.18)
 elif name=="jump":
  # Landing/root ascent is controlled by Jolt; local tuck is timed in-place.
  intensity=math.sin(math.pi*t)**2
  prep=math.sin(math.pi*min(t,0.20)/0.20)**2 if t<0.20 else 0.
  setp("pelvis",(0.,0.,-0.035*prep),(0.03*intensity,0.,0.))
  setp("spinea",rot=(0.045*intensity,0.,0.))
  for side in ("l","r"):
   rest=rig.rest_pos[rig.index[side+"_ankle"]]
   rig.solve_leg(edits,side,add(rest,(0.,0.16*intensity,0.05*intensity)))
   edit_shoulder_world(rig,edits,side,-0.12*intensity)
   edit_elbow_world(rig,edits,side,0.22*intensity)
 elif name=="fall":
  # Airborne anticipation; no ground-contact enforcement in world while
  # Jolt pawn descends, but feet are even and symmetrically tucked.
  intensity=0.5+0.04*math.cos(phi)
  setp("spinea",rot=(0.05,0.,0.))
  for side in ("l","r"):
   rest=rig.rest_pos[rig.index[side+"_ankle"]]
   rig.solve_leg(edits,side,add(rest,(0.,0.06*intensity,0.04*intensity)))
   edit_shoulder_world(rig,edits,side,0.08*intensity)
   edit_elbow_world(rig,edits,side,0.12*intensity)
 elif name=="obstacle_brace":
  # A brief recoil with both feet planted. The rise is faster than recovery.
  phase=t/.60 if t<=.30 else .50+(t-.30)/1.40
  weight=math.sin(math.pi*phase)**2
  setp("pelvis",(0.,0.,-0.075*weight),(-0.04*weight,0.,0.))
  setp("spinea",rot=(-0.11*weight,0.,0.))
  setp("heada",rot=(0.04*weight,0.,0.))
  for side in ("l","r"):
   rig.solve_leg(edits,side,rig.rest_pos[rig.index[side+"_ankle"]])
   edit_shoulder_world(rig,edits,side,-0.35*weight)
   edit_elbow_world(rig,edits,side,0.06+0.50*weight)
 elif name.startswith("land_"):
  strength={"land_soft":0.060,"land_medium":0.115,"land_hard":0.170}[name]
  weight=math.sin(math.pi*t)**2
  setp("pelvis",(0.,0.,-strength*weight),(0.06*weight,0.,0.))
  setp("spinea",rot=(0.10*weight,0.,0.))
  for side in ("l","r"):
   rig.solve_leg(edits,side,rig.rest_pos[rig.index[side+"_ankle"]])
   edit_shoulder_world(rig,edits,side,0.04*weight)
   edit_elbow_world(rig,edits,side,0.10*weight)
 else:
  # Idle: periodic breath/small upper-body counter motion; feet unmodified.
  setp("spinea",rot=(0.009*breath,0.,0.))
  setp("spineb",rot=(0.006*breath,0.,0.))
  setp("heada",rot=(0.,0.007*math.sin(phi),0.))
  for side in ("l","r"):
   edit_shoulder_world(rig,edits,side,0.)
   edit_elbow_world(rig,edits,side,0.06)
 return edits

def edit_shoulder_world(rig,edits,side,forward_angle):
 name=side+"_shoulder"
 idx=rig.index[name]
 parent=rig.parent[idx]
 P,Q=rig.fk(edits,required=(parent,))
 q0=unit(mul(Q[parent],rig.local_rot[idx]))
 # Keep the arm close to the torso (world Z adduction), then swing
 # front/back in the sagittal plane (world X). Rotation about world Y
 # used to spread the arms sideways and caused the zombie-like gait.
 side_sign=1 if side=="l" else -1
 add_angle=-0.17*side_sign
 adduct=(0.,0.,math.sin(add_angle/2),math.cos(add_angle/2))
 sagittal=(math.sin(forward_angle/2),0.,0.,math.cos(forward_angle/2))
 desired=unit(mul(sagittal,mul(adduct,q0)))
 local=unit(mul(inv(Q[parent]),desired))
 edits[name]=((0.,0.,0.),unit(mul(inv(rig.local_rot[idx]),local)))

def edit_elbow_world(rig,edits,side,bend):
 """Natural elbow flex in the world sagittal plane, not native local Euler."""
 name=side+"_elbow"
 i=rig.index[name]
 parent=rig.parent[i]
 _,Q=rig.fk(edits,required=(parent,))
 q=unit(mul(Q[parent],rig.local_rot[i]))
 a=-max(0.,min(.65,bend))
 r=(math.sin(a/2),0.,0.,math.cos(a/2))
 local=unit(mul(inv(Q[parent]),unit(mul(r,q))))
 edits[name]=((0.,0.,0.),unit(mul(inv(rig.local_rot[i]),local)))

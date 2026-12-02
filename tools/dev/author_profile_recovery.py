#!/usr/bin/env python3
"""Original profile-driven recovery YCDs. Kinematic get-up, not active ragdoll.
Only root translation and local rotations are authored. Source topology and
bind transforms are verified for every profile sharing the generated library.
"""
from pathlib import Path
import argparse,sys,math,struct,json,zlib,hashlib,xml.etree.ElementTree as ET
sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from blake3 import blake3
from tools.dev.rig_abi_inspect import unzip
from tools.dev.character_motion_solver import mul,inv,unit,rotate,add,sub,scale,dot,length,normalized,fromto,cross
BASE=Path(__file__).resolve().parents[2]/'engine/northstarcpp/resources/sharedAssets'
VARIANTS=BASE/'characters/humanoid/variants'
ROLES=('getup_front','getup_back','getup_left','getup_right')
FRAMES=97
def qaxis(a,angle):
 return (*scale(normalized(a),math.sin(angle/2)),math.cos(angle/2))
def mix(a,b,t):return add(scale(a,1-t),scale(b,t))
def ease(t):t=max(0.,min(1.,t));return t*t*(3-2*t)
def blendq(a,b,t):
 if dot4(a,b)<0:b=tuple(-v for v in b)
 return unit(tuple(x*(1-t)+y*t for x,y in zip(a,b)))
def dot4(a,b):return sum(x*y for x,y in zip(a,b))
def records(path):
 rows=[x.split() for x in path.read_text(encoding='utf8').splitlines() if x.strip()]
 return [list(map(int,x[1:3])) for x in rows if x[0]=='body'],[list(map(int,x[1:])) for x in rows if x[0]=='support_limb'],[list(map(float,x[1:])) for x in rows if x[0]=='hinge_limb'],next(list(map(float,x[1:])) for x in rows if x[0]=='basis')
def author(ymt,profile):
 doc=ET.fromstring(unzip(ymt));js=[j.attrib for j in doc.iter('Joint')]
 parent=[int(j['parent_index']) for j in js]
 P=[tuple(float(j['t'+c]) for c in 'xyz') for j in js]
 Q=[unit(tuple(float(j['q'+c]) for c in 'xyzw')) for j in js]
 S=[tuple(float(j['s'+c]) for c in 'xyz') for j in js]
 assert all(max(abs(x-1) for x in s)<1.e-5 for s in S)
 bodies,legs,hinges,basis=records(profile)
 hip=bodies[0][0];root=hip
 while parent[root]>=0:root=parent[root]
 forward,right=tuple(basis[:3]),tuple(basis[3:])
 up=normalized(cross(forward,right))
 assert dot(up,(0,1,0))>.99
 def fk(p,q):
  gp=[];gq=[]
  for i,k in enumerate(parent):
   gp.append(p[i] if k<0 else add(gp[k],rotate(gq[k],p[i])))
   gq.append(q[i] if k<0 else unit(mul(gq[k],q[i])))
  return gp,gq
 rest,restq=fk(P,Q)
 def worldq(p,q,i,w):
  _,gq=fk(p,q);q[i]=unit(w if parent[i]<0 else mul(inv(gq[parent[i]]),w))
 def solve(p,q,chain,goal,pole,terminal):
  a,b,c=chain;gp,gq=fk(p,q);origin=gp[a];l1,l2=length(P[b]),length(P[c])
  direction=sub(goal,origin);d=length(direction)
  if d<1.e-7:return
  axis=scale(direction,1/d);d=max(abs(l1-l2)+.012,min(l1+l2-.001,d))
  end=add(origin,scale(axis,d))
  projected=sub(pole,scale(axis,dot(pole,axis)))
  if length(projected)<.01:projected=sub(right,scale(axis,dot(right,axis)))
  bend=normalized(projected);along=(l1*l1-l2*l2+d*d)/(2*d)
  knee=add(origin,add(scale(axis,along),scale(bend,math.sqrt(max(0,l1*l1-along*along)))))
  worldq(p,q,a,mul(fromto(rotate(gq[a],P[b]),sub(knee,origin)),gq[a]))
  gp,gq=fk(p,q)
  worldq(p,q,b,mul(fromto(rotate(gq[b],P[c]),sub(end,knee)),gq[b]))
  worldq(p,q,c,terminal)
 def pose(role,t):
  p=list(P);q=list(Q)
  if t>=1:return p,q
  # Lying -> roll toward sitting/crouching -> supported extension.
  # The two-bone solver uses actual bind lengths, not edited translations.
  axis=right if role<2 else forward
  sign=1 if role in (0,2) else -1
  roll=1-ease(t/.40)
  crouch=ease((t-.24)/.18)*(1-ease((t-.52)/.48))
  turn=qaxis(axis,sign*math.pi*.5*roll)
  lean=qaxis(right,.30*crouch)
  orientation=unit(mul(lean,turn))
  worldq(p,q,hip,mul(orientation,restq[hip]))
  height=rest[hip][1]*(1-roll)-.40*crouch+.25*roll
  height=max(.25,height)
  gp,gq=fk(p,q)
  p[root]=add(p[root],sub((rest[hip][0],height,rest[hip][2]),gp[hip]))
  plant=ease((t-.10)/.38)
  for limb in legs:
   chain=[bodies[i][0] for i in limb];a,b,c=chain
   gp,gq=fk(p,q)
   goal=mix(gp[c],rest[c],plant)
   goal=(goal[0],max(rest[c][1],goal[1]),goal[2])
   solve(p,q,chain,goal,forward,blendq(gq[c],restq[c],plant))
  for h in hinges:
   chain=[bodies[int(i)][0] for i in h[:3]]
   if any(chain==[bodies[i][0] for i in l] for l in legs):continue
   gp,gq=fk(p,q)
   side=1 if dot(sub(rest[chain[0]],rest[hip]),right)>0 else -1
   brace=roll*.55+crouch*.8
   hand=(rest[hip][0]+right[0]*side*.33,.09,rest[hip][2]+forward[2]*.35)
   target=mix(gp[chain[2]],hand,min(1,brace))
   target=(target[0],max(.08,target[1]),target[2])
   solve(p,q,chain,target,scale(right,side),gq[chain[2]])
  # Ease out residual IK offsets into the exact bind standing pose.
  end=ease((t-.87)/.13)
  q=[blendq(x,y,end) for x,y in zip(q,Q)]
  p[root]=mix(p[root],P[root],end)
  assert all(p[i]==P[i] for i in range(len(P)) if i!=root)
  return p,q
 result={}
 for role,name in enumerate(ROLES):
  n=len(js);keys=bytearray(struct.pack('<'+str(n)+'I',*range(n)))
  for f in range(FRAMES):
   p,q=pose(role,f/(FRAMES-1))
   for i in range(n):
    values=(*p[i],*q[i],*S[i])
    assert all(math.isfinite(v) for v in values)
    keys.extend(struct.pack('<10f',*values))
  label=name.encode()+b'\0';string_off=112;data_off=(string_off+len(label)+15)&~15
  raw=bytearray(data_off);struct.pack_into('<IIQQQQ',raw,0,3,1,48,string_off,0,data_off)
  raw[string_off:string_off+len(label)]=label
  struct.pack_into('<IIffI',raw,64,n,FRAMES,(FRAMES-1)/30,30.,0)
  struct.pack_into('<QQ',raw,88,data_off,len(keys));raw.extend(keys)
  zipped=zlib.compress(bytes(raw),level=9,wbits=-15)
  path='characters/humanoid/animations/recovery/'+name+'.ycd'
  meta={'schema':'newengine.asset.list_file.header_metadata','logical_path':path,
    'content_kind':'ycd_clip_dictionary','source_format':'northstar.authored.profile-recovery.v1',
    'source_game_animation':False,'root_motion':'root_only','skeleton_sha256':hashlib.sha256(ymt.read_bytes()).hexdigest(),
    'entries':[{'name':name,'dependencies':[{'kind':'skeleton','reference':str(ymt.relative_to(BASE)).replace('\\','/')}]}]}
  header=bytearray(64);header[:4]=b'NEF8';struct.pack_into('<BBHHHIQQ',header,4,2,6,11,7,2,1,len(zipped),len(raw))
  header[32:64]=blake3(bytes(raw)).digest()
  result[name]=bytes(header)+json.dumps(meta,separators=(',',':')).encode()+zipped
 return result
def main(apply):
 profiles=sorted(VARIANTS.glob('*/models/*.ydd.endorphin'))
 canonical=next(p for p in profiles if p.name.startswith('female_urban_01'))
 ymt=canonical.with_name(canonical.name.replace('.ydd.endorphin','.skeleton.ymt'))
 for p in profiles:
  assert p.with_name(p.name.replace('.ydd.endorphin','.skeleton.ymt')).read_bytes()==ymt.read_bytes(),p
  assert records(p)==records(canonical),p
 assets=author(ymt,canonical)
 for role,(name,asset) in enumerate(assets.items()):
  target=BASE/'characters/humanoid/animations/recovery'/f'{name}.ycd'
  if target.exists() and target.read_bytes()!=asset:raise FileExistsError(target)
  if apply:target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(asset)
  print(name,len(asset),'bytes',FRAMES,'frames')
 if apply:
  for p in profiles:
   s=p.read_text(encoding='utf8')
   expected=[f'recovery {i} characters/humanoid/animations/recovery/{name}.ycd@{name}' for i,name in enumerate(ROLES)]
   existing=[x for x in s.splitlines() if x.startswith('recovery ')]
   if existing==expected:continue
   if existing:raise ValueError('Existing recovery records: '+str(p))
   p.write_text(s.rstrip()+'\n'+'\n'.join(expected)+'\n',encoding='utf8')
if __name__=='__main__':
 a=argparse.ArgumentParser();a.add_argument('--apply',action='store_true');main(a.parse_args().apply)

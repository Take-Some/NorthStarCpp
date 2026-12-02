"""Bounded local garment fitting. Offline QA, not a cloth simulation.
Move welded outer vertices along a local inner-surface normal; preserve
UVs, weights, indices and materials. Reject worse candidates.
"""
import math,struct
from collections import defaultdict
from tools.qa.wardrobe_geometry import (Grid,triangles,unpack,bounds,add,sub,mul,dot,cross,unit,collision)
def length(v):return math.sqrt(dot(v,v))
def limit(v,d):
 l=length(v);return mul(v,min(1.,d/max(l,1.e-12)))
def projected_inside(p,t):
 a,b,c=t;e=sub(b,a);f=sub(c,a);n=unit(cross(e,f))
 if not any(n):return None
 d=dot(sub(p,a),n);q=sub(sub(p,mul(n,d)),a)
 ee=dot(e,e);ef=dot(e,f);ff=dot(f,f);det=ee*ff-ef*ef
 if det<1.e-18:return None
 u=(ff*dot(q,e)-ef*dot(q,f))/det;v=(ee*dot(q,f)-ef*dot(q,e))/det
 if min(u,v,1-u-v)<-1.e-5:return None
 return d,n
def rebuild(part,positions):
 name,mat,nv,ni,_,raw=part
 buf=bytearray(raw);vs,idx=unpack(part)
 # Reconstruct normal delta relative to source face normals, preserving
 # authored hard-edge normals and leaving UV/skin/index bytes untouched.
 delta=[[0.,0.,0.] for _ in vs]
 for a,b,c in idx:
  old=cross(sub(vs[b][:3],vs[a][:3]),sub(vs[c][:3],vs[a][:3]))
  new=cross(sub(positions[b],positions[a]),sub(positions[c],positions[a]))
  d=sub(new,old)
  for i in (a,b,c):
   for k in range(3):delta[i][k]+=d[k]
 areas=[0.]*nv
 for a,b,c in idx:
  ar=length(cross(sub(vs[b][:3],vs[a][:3]),sub(vs[c][:3],vs[a][:3])))
  for i in (a,b,c):areas[i]+=ar
 for i,p in enumerate(positions):
  n=unit(add(vs[i][3:6],mul(delta[i],1/max(areas[i],1.e-10))))
  if not any(n):n=vs[i][3:6]
  struct.pack_into("<6f",buf,i*32,*p,*n)
  assert buf[i*32+24:i*32+32]==raw[i*32+24:i*32+32]
 assert buf[nv*32:]==raw[nv*32:]
 # Recompute bounds using float32 packed positions, not double intermediates.
 pos=[struct.unpack_from("<3f",buf,i*32) for i in range(nv)]
 lo,hi=bounds(pos)
 return name,mat,nv,ni,list(lo+hi),bytes(buf)
def fit(inner,outer,baseline=None,iterations=6,clearance=.003,max_offset=.025,constrained=False,warm_start=None):
 baseline=baseline or collision(inner,outer)
 grid=Grid(triangles(inner));norms=[unit(cross(sub(t[1],t[0]),sub(t[2],t[0]))) for t in grid.tris]
 groups={};rest=[];normal=[];maps=[];edges=set()
 for part in outer:
  vs,idx=unpack(part);mapping=[]
  for v in vs:
   key=tuple(round(x/1.e-5) for x in v[:3])
   if key not in groups:
    groups[key]=len(rest);rest.append(v[:3]);normal.append(v[3:6])
   mapping.append(groups[key])
  maps.append(mapping)
  for tri in idx:
   for i,j in zip(tri,(tri[1],tri[2],tri[0])):
    a,b=sorted((mapping[i],mapping[j]))
    if a!=b and length(sub(rest[a],rest[b]))>.0005:edges.add((a,b))
 # Build immutable constraints from actual source vertices, not rounded weld positions.
 faces=[];opposites=defaultdict(set)
 for part,m in zip(outer,maps):
  vs,idx=unpack(part)
  for a,b,c in idx:
   g=(m[a],m[b],m[c]);v=tuple(vs[i][:3] for i in (a,b,c))
   n=cross(sub(v[1],v[0]),sub(v[2],v[0]));area=length(n)
   if area>1.e-9:faces.append((g,v,mul(n,1/area),area))
   for i,j,k in ((g[0],g[1],g[2]),(g[1],g[2],g[0]),(g[2],g[0],g[1])):
    if len(set(g))==3:opposites[tuple(sorted((i,j)))].add(k)
 bending=set()
 for adjacent in opposites.values():
  if len(adjacent)==2:
   a,b=sorted(adjacent);d=length(sub(rest[a],rest[b]))
   if d>.001:bending.add((a,b,d))
 bending=sorted(bending)
 def invalid_groups(candidate):
  bad=set();minimum=1.
  for g,v,n,area in faces:
   a,b,c=[add(p,sub(candidate[i],rest[i])) for p,i in zip(v,g)]
   # Evaluate the actual float32 positions emitted in the YDD.
   a,b,c=[struct.unpack("<3f",struct.pack("<3f",*p)) for p in (a,b,c)]
   ratio=dot(cross(sub(b,a),sub(c,a)),n)/area
   minimum=min(minimum,ratio)
   if ratio<.20:bad.update(g)
  return bad,minimum
 edges=sorted(edges);neighbors=defaultdict(list);edge_rest={}
 for a,b in edges:
  neighbors[a].append(b);neighbors[b].append(a);edge_rest[a,b]=length(sub(rest[a],rest[b]))
 trials=[];pos=list(rest);best=outer;best_audit=baseline;best_stats={"movedGroups":0,"maxOffsetM":0.,"maxEdgeRatio":1.,"minEdgeRatio":1.}
 if constrained and warm_start is not None:
  offsets=[None]*len(rest)
  for source,previous,m in zip(outer,warm_start,maps):
   assert source[:4]==previous[:4]
   av,ai=unpack(source);bv,bi=unpack(previous);assert ai==bi
   for a,b,i in zip(av,bv,m):
    d=sub(b[:3],a[:3])
    if offsets[i] is None:offsets[i]=d
    elif length(sub(offsets[i],d))>1.e-6:raise ValueError("Warm start breaks welded seam")
  pos=[add(r,limit(d,max_offset)) for r,d in zip(rest,offsets)]
  # Fix only the vicinity of invalid faces; avoid shrinking the entire field.
  for _ in range(24):
   bad,_=invalid_groups(pos)
   if not bad:break
   for i in bad:pos[i]=mul(add(pos[i],rest[i]),.5)
  if invalid_groups(pos)[0]:pos=list(rest)
  ratios=[length(sub(pos[a],pos[b]))/edge_rest[a,b] for a,b in edges]
  for _ in range(16):
   bad=set()
   for a,b in edges:
    ratio=length(sub(pos[a],pos[b]))/edge_rest[a,b]
    if ratio<.70 or ratio>1.35:bad.update((a,b))
   bad.update(invalid_groups(pos)[0])
   if not bad:break
   for i in bad:pos[i]=mul(add(pos[i],rest[i]),.5)
  ratios=[length(sub(pos[a],pos[b]))/edge_rest[a,b] for a,b in edges]
  bad,minimum=invalid_groups(pos)
  if bad or min(ratios)<.70 or max(ratios)>1.35:pos=list(rest)
  else:
   fitted=[rebuild(p,[add(v[:3],sub(pos[i],rest[i])) for v,i in zip(unpack(p)[0],m)]) for p,m in zip(outer,maps)]
   audit=collision(inner,fitted)
   ds=[length(sub(p,r)) for p,r in zip(pos,rest)]
   trials.append(dict(iteration=0,factor=1.,pairs=audit["intersectionPairs"],maxOffsetM=max(ds),maxEdgeRatio=max(ratios),minEdgeRatio=min(ratios),minProjectedAreaRatio=minimum))
   if audit["intersectionPairs"]<best_audit["intersectionPairs"]:
    best,best_audit,best_stats=fitted,audit,dict(movedGroups=sum(x>1.e-5 for x in ds),maxOffsetM=max(ds),maxEdgeRatio=max(ratios),minEdgeRatio=min(ratios),minProjectedAreaRatio=minimum)

 for it in range(iterations):
  target=[]
  for i,p in enumerate(pos):
   radius=.020;box=(sub(p,(radius,)*3),add(p,(radius,)*3))
   nearest=None
   for j in grid.query(box):
    if dot(normal[i],norms[j])<.35:continue
    hit=projected_inside(p,grid.tris[j])
    if hit is not None and abs(hit[0])<=radius and (nearest is None or abs(hit[0])<abs(nearest[0])):nearest=hit
   d=(0.,0.,0.)
   if nearest and nearest[0]<clearance:d=mul(nearest[1],min(.007,clearance-nearest[0]))
   target.append(limit(add(sub(p,rest[i]),d),max_offset))
  # diffuse displacement rather than geometry; avoid global scale changes.
  nxt=[]
  for i,d in enumerate(target):
   near=neighbors[i]
   avg=mul(tuple(sum(target[j][k] for j in near) for k in range(3)),1/len(near)) if near else d
   nxt.append(add(rest[i],limit(add(mul(d,.8),mul(avg,.2)),max_offset)))
  # Edge constraints, local to welded rest topology.
  for _ in range(5):
   for a,b in edges:
    d=sub(nxt[b],nxt[a]);l=length(d);ref=edge_rest[a,b]
    want=max(.8*ref,min(1.2*ref,l))
    if l>1.e-10 and abs(want-l)>1.e-8:
     step=mul(d,(l-want)*.5/l)
     nxt[a]=add(rest[a],limit(sub(add(nxt[a],step),rest[a]),max_offset))
     nxt[b]=add(rest[b],limit(sub(sub(nxt[b],step),rest[b]),max_offset))
  if constrained:
   # Opposite-vertex distance is a bending proxy, not a dihedral XPBD solver.
   for a,b,ref in bending:
    d=sub(nxt[b],nxt[a]);l=length(d);want=max(.85*ref,min(1.15*ref,l))
    if l>1.e-10 and abs(want-l)>1.e-8:
     step=mul(d,.25*(l-want)/l)
     nxt[a]=add(rest[a],limit(sub(add(nxt[a],step),rest[a]),max_offset))
     nxt[b]=add(rest[b],limit(sub(sub(nxt[b],step),rest[b]),max_offset))
   # Local backtracking of only offending welded groups. Start from last
   # safe position. If no safe step exists, retain the previous iterate.
   for _ in range(12):
    bad,_=invalid_groups(nxt)
    if not bad:break
    for i in bad:nxt[i]=mul(add(nxt[i],pos[i]),.5)
   if invalid_groups(nxt)[0]:nxt=list(pos)
  pos=nxt
  ratios=[length(sub(pos[a],pos[b]))/edge_rest[a,b] for a,b in edges]
  offsets=[length(sub(p,r)) for p,r in zip(pos,rest)]
  stats={"movedGroups":sum(x>1.e-5 for x in offsets),"maxOffsetM":max(offsets),"maxEdgeRatio":max(ratios),"minEdgeRatio":min(ratios)}
  # Backtrack a globally reduced local displacement if an edge bound
  # fails. No uniform scaling of the actual character or garment.
  for factor in (1.,.5,.25,.125,.0625):
   candidate=[add(r,mul(sub(p,r),factor)) for p,r in zip(pos,rest)]
   ratios=[length(sub(candidate[a],candidate[b]))/edge_rest[a,b] for a,b in edges]
   if min(ratios)<.70 or max(ratios)>1.35:continue
   minimum=1.
   if constrained:
    bad,minimum=invalid_groups(candidate)
    if bad:continue
   fitted=[rebuild(p,[add(v[:3],sub(candidate[i],rest[i])) for v,i in zip(unpack(p)[0],m)]) for p,m in zip(outer,maps)]
   audit=collision(inner,fitted)
   trials.append(dict(iteration=it+1,factor=factor,pairs=audit["intersectionPairs"],maxOffsetM=max(offsets)*factor,maxEdgeRatio=max(ratios),minEdgeRatio=min(ratios),minProjectedAreaRatio=minimum))
   if audit["intersectionPairs"]<best_audit["intersectionPairs"]:
    best,best_audit,best_stats=fitted,audit,dict(movedGroups=sum(x*factor>1.e-5 for x in offsets),maxOffsetM=max(offsets)*factor,maxEdgeRatio=max(ratios),minEdgeRatio=min(ratios),minProjectedAreaRatio=minimum)
   break
  if not best_audit["intersectionPairs"]:break
 return best,{"method":"constrained-local-fit-v2" if constrained else "welded-local-normal-fit-v1","before":baseline,"after":best_audit,**best_stats,"maxAllowedOffsetM":max_offset,"iterations":iterations,"trials":trials,"orientationGuard":constrained,"minimumProjectedAreaRatio":.20 if constrained else None,"bendingConstraints":len(bending) if constrained else 0,"admitted":False}

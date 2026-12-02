"""Bind-pose garment geometry QA. All coordinates are authored mesh space.
Conservative sampled coverage, and non-coplanar triangle intersections.
This is an offline screening tool, not a cloth solver or proof across animation.
"""
import math,struct,itertools,hashlib
from collections import defaultdict
EPS=1.e-8
def sub(a,b):return tuple(x-y for x,y in zip(a,b))
def add(a,b):return tuple(x+y for x,y in zip(a,b))
def mul(a,s):return tuple(x*s for x in a)
def dot(a,b):return sum(x*y for x,y in zip(a,b))
def cross(a,b):return (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])
def unit(v):
 l=math.sqrt(dot(v,v));return mul(v,1/l) if l>EPS else (0.,0.,0.)
def bounds(points):
 return tuple(min(p[k] for p in points) for k in range(3)),tuple(max(p[k] for p in points) for k in range(3))
def overlap(a,b):
 return all(a[0][k]<=b[1][k]+EPS and b[0][k]<=a[1][k]+EPS for k in range(3))
def segment_triangle(a,b,tri,strict=False):
 # Moller-Trumbore; do not classify coplanar faces as penetration.
 d=sub(b,a);e1=sub(tri[1],tri[0]);e2=sub(tri[2],tri[0]);p=cross(d,e2);det=dot(e1,p)
 if abs(det)<EPS:return None
 inv=1/det;t=sub(a,tri[0]);u=dot(t,p)*inv
 if u<-EPS or u>1+EPS:return None
 q=cross(t,e1);v=dot(d,q)*inv
 if v<-EPS or u+v>1+EPS:return None
 r=dot(e2,q)*inv
 if strict:return r if EPS<r<1-EPS and u>EPS and v>EPS and u+v<1-EPS else None
 return r if EPS<r<=1+EPS else None
def triangle_intersection(a,b):
 if not overlap(bounds(a),bounds(b)):return False
 return any(segment_triangle(x[i],x[(i+1)%3],y,True) is not None for x,y in ((a,b),(b,a)) for i in range(3))
def unpack(part):
 name,_,nv,ni,_,data=part
 vs=[struct.unpack_from("<6f",data,i*32) for i in range(nv)]
 ids=struct.unpack_from("<"+str(ni)+"I",data,nv*80)
 return vs,[ids[i:i+3] for i in range(0,ni,3)]
def triangles(parts):
 for p in parts:
  vs,indices=unpack(p)
  for ids in indices:
   yield tuple(vs[i][:3] for i in ids)
class Grid:
 def __init__(self,tris,step=.025):
  self.tris=list(tris);self.step=step;self.cells=defaultdict(list);self.boxes=[bounds(t) for t in self.tris]
  for i,b in enumerate(self.boxes):
   for k in self.keys(b):self.cells[k].append(i)
 def keys(self,b):
  ranges=[range(math.floor((a-EPS)/self.step),math.floor((z+EPS)/self.step)+1) for a,z in zip(*b)]
  return itertools.product(*ranges)
 def query(self,b):
  out=set()
  for k in self.keys(b):out.update(self.cells.get(k,()))
  return (i for i in sorted(out) if overlap(b,self.boxes[i]))
 def covered(self,p,n,depth=.045):
  n=unit(n)
  if not any(n):return False
  a=add(p,mul(n,.0005));b=add(p,mul(n,depth))
  for i in self.query(bounds((a,b))):
   t=self.tris[i]
   # Require garment normal to face generally outward. Reject reversed
   # or tangential hits rather than deleting potentially visible skin.
   normal=unit(cross(sub(t[1],t[0]),sub(t[2],t[0])))
   if dot(n,normal)>.15 and segment_triangle(a,b,t) is not None:return True
  return False
def collision(inner,outer):
 a=list(triangles(inner));g=Grid(triangles(outer));hits=0;affected=0;tested=0
 for t in a:
  count=0
  for i in g.query(bounds(t)):
   tested+=1
   if triangle_intersection(t,g.tris[i]):count+=1
  hits+=count;affected+=bool(count)
 return {"method":"bind-pose-grid-strict-segment-triangle-v1","innerTriangles":len(a),"outerTriangles":len(g.tris),
         "testedPairs":tested,"intersectionPairs":hits,"affectedInnerTriangles":affected,
         "status":"intersection_detected" if hits else "no_strict_crossing_detected","animationVerified":False,"coplanarVerified":False}
def mask(vs,indices,g):
 # Four samples per triangle. Keep ambiguous triangles visible.
 visible=[];hidden=[];memo={}
 def sample(i):
  if i not in memo:memo[i]=g.covered(vs[i][:3],vs[i][3:6])
  return memo[i]
 for j,tri in enumerate(indices):
  if all(sample(i) for i in tri):
   center=tuple(sum(vs[i][k] for i in tri)/3 for k in range(6))
   if g.covered(center[:3],center[3:]):hidden.append(j);continue
  visible.append(j)
 return visible,hidden
def body_mask(parts,clothes):
 g=Grid(triangles(clothes));result=[]
 for p in parts:
  vs,indices=unpack(p);visible,hidden=mask(vs,indices,g)
  # Bit 1 = hidden; indices reference original triangle order, immutable
  # source fingerprint prevents applying a mask to a changed topology.
  bits=bytearray((len(indices)+7)//8)
  for i in hidden:bits[i//8]|=1<<(i%8)
  result.append({"section":p[0],"triangles":len(indices),"hidden":len(hidden),"visible":len(visible),
    "maskHex":bits.hex(),"sourceSha256":hashlib.sha256(p[-1]).hexdigest()})
 return result
def selftest():
 a=((0.,0.,0.),(1.,0.,0.),(0.,1.,0.))
 b=((.2,.2,-1.),(.2,.2,1.),(.7,.2,0.))
 c=tuple(add(x,(0.,0.,2.)) for x in a)
 assert triangle_intersection(a,b) and not triangle_intersection(a,c)
 g=Grid([((0.,0.,.02),(1.,0.,.02),(0.,1.,.02))])
 vs=[(.1,.1,0.,0.,0.,1.),(.2,.1,0.,0.,0.,1.),(.1,.2,0.,0.,0.,1.),(.9,.9,0.,0.,0.,1.)]
 assert mask(vs,[(0,1,2),(0,1,3)],g)==([1],[0])
 assert not g.covered(vs[0][:3],(0,0,-1))
 print("WARDROBE_GEOMETRY_SELFTEST_PASS")
if __name__=="__main__":selftest()

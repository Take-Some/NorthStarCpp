"""Audit skinned pose exports from the native C++ runtime.
Use sampled animated coverage only for QA-baked geometry, never as admission.
"""
from pathlib import Path
import json,struct,hashlib,math,sys
from tools.qa import cook_character_wardrobe as w
from tools.qa.wardrobe_geometry import Grid,bounds,triangle_intersection
def read_pose(path):
 data=path.read_bytes();assert data[:4]==b'NWP1'
 count=struct.unpack_from('<I',data,4)[0];i=8;sections={}
 for _ in range(count):
  n=struct.unpack_from('<I',data,i)[0];i+=4
  name=data[i:i+n].decode();i+=n
  count=struct.unpack_from('<I',data,i)[0];i+=4
  assert name not in sections and i+count*72<=len(data)
  sections[name]=[tuple(struct.unpack_from('<6f',data,i+j*72+k*24) for k in range(3)) for j in range(count)]
  i+=count*72
 assert i==len(data)
 return sections
def audit(sections):
 inner=[tuple(v[:3] for v in t) for k,v in sections.items() if k.startswith('shirt') for t in v]
 outer=[tuple(v[:3] for v in t) for k,v in sections.items() if k.startswith('jacket') for t in v]
 assert inner and outer
 g=Grid(outer);hits=0;affected=0;tested=0
 for t in inner:
  count=0
  for i in g.query(bounds(t)):
   tested+=1
   if triangle_intersection(t,g.tris[i]):count+=1
  hits+=count;affected+=bool(count)
 g=Grid(inner+outer);covered={}
 for name,tris in sections.items():
  if not name.startswith(('hands','upper_exposed_skin_')):continue
  memo={};covered[name]=set()
  def hit(v):
   if v not in memo:memo[v]=g.covered(v[:3],v[3:6])
   return memo[v]
  for i,t in enumerate(tris):
   if all(hit(v) for v in t):
    center=tuple(sum(v[k] for v in t)/3 for k in range(6))
    if g.covered(center[:3],center[3:]):covered[name].add(i)
 return dict(intersectionPairs=hits,affectedInnerTriangles=affected,testedPairs=tested),covered
def apply_body_mask(part,mask):
 name,mat,nv,ni,box,raw=part
 if not name.startswith(('hands','upper_exposed_skin_')):raise ValueError('Not an approved body section')
 if mask['section']!=name or mask['triangles']!=ni//3 or mask['sourceSha256']!=hashlib.sha256(raw).hexdigest():raise ValueError('Mask topology mismatch')
 bits=bytes.fromhex(mask['maskHex'])
 if len(bits)!=(ni//3+7)//8 or (ni//3%8 and bits[-1]>>(ni//3%8)):raise ValueError('Mask length/padding')
 hidden=[i for i in range(ni//3) if bits[i//8]&(1<<(i%8))]
 if len(hidden)!=mask['hidden'] or ni//3-len(hidden)!=mask['visible'] or len(hidden)==ni//3:raise ValueError('Mask count')
 hidden=set(hidden);start=nv*80
 indices=b''.join(raw[start+i*12:start+(i+1)*12] for i in range(ni//3) if i not in hidden)
 return name,mat,nv,len(indices)//4,box,raw[:start]+indices
def main():
 constrained="--constrained" in sys.argv
 p=w.ROOT/'out/qa/character_wardrobe'/('v5_poses' if constrained else 'v4_poses')
 report=json.loads((w.SH/'characters/wardrobe'/('constrained_fitting_qa.json' if constrained else 'fitting_qa.json')).read_text('utf8'))
 rows=[]
 for row in report['rows']:
  if 'fitted' not in row:continue
  refs=[row['original'],row['fitted']['model']]
  if not list(p.glob(Path(refs[0]).stem+'*.bin')):continue
  result=[]
  for ref in refs:
   frames=[];persistent=None
   for clip in ('idle','walk','run'):
    for sample in range(3):
     filename=Path(ref).stem+'_'+clip+'_'+str(sample)+'.bin'
     audit_result,covers=audit(read_pose(p/filename))
     if persistent is None:persistent=covers
     else:
      assert persistent.keys()==covers.keys()
      for k in persistent:persistent[k]&=covers[k]
     frames.append(dict(clip=clip,sample=sample,**audit_result,covered={k:len(v) for k,v in covers.items()}))
   masks=[]
   # Only use triangles also covered in bind pose.
   from tools.qa.wardrobe_geometry import body_mask
   b,r,parts=w.read(ref);skin=[x for x in parts if x[0].startswith(('hands','upper_exposed_skin_'))]
   garments=[x for x in parts if x[0].startswith(('shirt','jacket'))]
   static=body_mask(skin,garments)
   for m in static:
    bits=bytes.fromhex(m['maskHex']);covered=persistent[m['section']]
    hidden={i for i in covered if bits[i//8]&(1<<(i%8))}
    out=bytearray(len(bits))
    for i in hidden:out[i//8]|=1<<(i%8)
    masks.append(dict(m,hidden=len(hidden),visible=m['triangles']-len(hidden),maskHex=out.hex()))
   stats=dict(model=ref,frames=frames,totalPairs=sum(x['intersectionPairs'] for x in frames),maxPairs=max(x['intersectionPairs'] for x in frames),persistentMasks=masks)
   if not constrained and ref==refs[1] and any(m['hidden'] for m in masks):
    by_name={m['section']:m for m in masks}
    masked=[apply_body_mask(x,by_name[x[0]]) if x[0] in by_name else x for x in parts]
    asset=w.emit('coverage_'+Path(ref).stem,'CoverageQA',masked,b,r,[ref],candidate=True)
    stats['maskedAsset']=asset
   print('ANIMATED_AUDIT',Path(ref).stem,'poses',len(frames),'pairs',stats['totalPairs'],'max',stats['maxPairs'],'persistent',sum(m['hidden'] for m in masks),flush=True)
   result.append(stats)
  rows.append(dict(original=result[0],fitted=result[1],admitted=False))
 result=dict(schema='northstar.wardrobe.animated.qa.v1',rows=rows,continuousCollision=False,animationVerified=False,automaticAdmission=False,maskPolicy='bind pose AND nine sampled poses; no production admission')
 (p.parent/('wardrobe_v5_animated_report.json' if constrained else 'wardrobe_v4_animated_report.json')).write_text(json.dumps(result,indent=2)+'\n','utf8')
 print('ANIMATED_QA_PASS',len(rows),sum(len(y['frames']) for x in rows for y in (x['original'],x['fitted'])))
if __name__=='__main__':main()

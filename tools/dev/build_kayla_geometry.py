#!/usr/bin/env python3
"""Derive Kayla's native NPC from NorthStar's existing rigged character assets.

Retained body/hair sections preserve topology, UV coordinates, triangle indices
and eight-channel skin palettes. Three clothed raw torso sections are omitted
from this derived outfit to prevent exposed skin breaking through the shirt.
Source positions/normals and material references are fitted, and spectacles are
added with Head weighting. No original asset is overwritten.
The fit is an artistic first pass from reference photographs, not a face scan.
"""
from pathlib import Path
import argparse,copy,hashlib,json,math,os,struct,sys,zlib
from xml.etree import ElementTree as ET

PREFIX='characters/humanoid/variants/kayla_photo'
MAT=PREFIX+'/materials/kayla.ymat@'
BODY='characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd'
HAIR='characters/wardrobe/Hair/cp77_female_midlength_wavy.ydd'
RIG='characters/humanoid/skeletons/female_base.ymt'
COVERED_BODY_SECTIONS=('skin_chest_skinned','skin_stomach_skinned','skin_hips_skinned')
COVERAGE_REPOSITORY='characters/wardrobe/repository.json'
BASIS=(-1.,0.,0.,0.,0.,1.,0.,0.,0.,0.,-1.,0.,0.,0.,0.,1.)
PARAMETERS={
 'forehead_width_increase':.04,'jaw_width_increase':.025,
 'upper_head_extension_m':.0045,'chin_drop_m':.002,
 'nose_bridge_projection_m':.0015,
 'hair_tip_extension_m':.245,'hair_extension_start_y_m':1.72,
 'shirt_lower_front_extension_m':.115,'shirt_lower_back_extension_m':.055,
 'glasses_lens_center_x_m':.0345,'glasses_center_y_m':1.693,
 'glasses_half_width_m':.028,'glasses_half_height_m':.0175,
 'glasses_tube_radius_m':.00115,
}

def require(value,message):
 if not value:raise ValueError(message)
def sha(data):return hashlib.sha256(data).hexdigest()
def smooth(a,b,x):
 t=max(0.,min(1.,(x-a)/(b-a)));return t*t*(3.-2.*t)
def gauss(x,c,s):return math.exp(-((x-c)/s)**2)
def dot(a,b):return sum(x*y for x,y in zip(a,b))
def sub(a,b):return tuple(x-y for x,y in zip(a,b))
def add(a,b):return tuple(x+y for x,y in zip(a,b))
def mul(a,s):return tuple(x*s for x in a)
def cross(a,b):return (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])
def norm(v):
 n=math.sqrt(dot(v,v));return tuple(x/n for x in v) if n>1e-12 else (0.,0.,1.)

def unpack(path,verify=True):
 data=path.read_bytes()
 require(len(data)>=64 and data[:4]==b'NEF8' and data[4]==2,'Expected native NEF8 v2: '+str(path))
 flags=struct.unpack_from('<H',data,8)[0]
 c,n=struct.unpack_from('<QQ',data,16)
 require(flags&1 and 0<c<=len(data)-64 and 0<n<=128*1024*1024,'Invalid NEF8 extent')
 d=zlib.decompressobj(-15);body=d.decompress(data[-c:],n+1)
 require(len(body)==n and d.eof and not d.unconsumed_tail,'NEF8 length mismatch')
 if verify:
  from blake3 import blake3
  require(flags&4 and blake3(body).digest()==data[32:64],'NEF8 BLAKE3 mismatch')
 return data,body

def read_model(path,verify=True):
 original,body=unpack(path,verify)
 version,nmodels,table,strings,ss,geo=struct.unpack_from('<IIQQQQ',body)
 require(version==4 and nmodels==1 and table==40,'Expected one YDD v4 drawable')
 count,nvtotal,nitotal=struct.unpack_from('<III',body,table+16)
 gc,gv=struct.unpack_from('<II',body,geo)
 require(count==gc and gv==1 and count<=128,'Invalid geometry table')
 basis=struct.unpack_from('<16f',body,geo+8)
 require(max(abs(a-b) for a,b in zip(basis,BASIS))<1e-6,'Unexpected mesh-to-skeleton basis')
 def string(offset):
  require(0<=offset<ss,'String outside table');at=strings+offset
  return body[at:body.index(b'\0',at,strings+ss)].decode('utf-8')
 at=geo+72;parts=[]
 for _ in range(count):
  name,material,nv,ni,*ext=struct.unpack_from('<4I6f2I',body,at);at+=48
  require(ext[-2:]==[1,48] and 0<nv<600000 and ni%3==0,'Invalid part format')
  vb=body[at:at+32*nv];sb=body[at+32*nv:at+80*nv];at+=80*nv
  ib=body[at:at+4*ni];at+=4*ni
  require(len(vb)==32*nv and len(sb)==48*nv and len(ib)==4*ni,'Short vertex buffers')
  vertices=list(struct.iter_unpack('<8f',vb));indices=list(struct.unpack('<'+str(ni)+'I',ib))
  require(max(indices)<nv and min(indices)>=0,'Index outside vertices')
  parts.append(dict(name=string(name),material=string(material),vertices=vertices,
                    skin_blob=sb,indices=indices,source_vertex_sha256=sha(vb),
                    source_skin_sha256=sha(sb),source_index_sha256=sha(ib)))
 require(at==len(body) and sum(len(p['vertices']) for p in parts)==nvtotal and
         sum(len(p['indices']) for p in parts)==nitotal,'Model totals mismatch')
 return original,parts

def head_fit(p):
 x,y,z=p;t=smooth(1.54,1.625,y)
 # Broad, exposed forehead and a softly rounded lower face. Eye positions move
 # less than a millimetre; the original 71-bone bind hierarchy remains exact.
 width=.025*gauss(y,1.615,.040)+.040*gauss(y,1.746,.043)
 x2=x*(1.+width*t)
 y2=y+.0045*smooth(1.690,1.800,y)-.002*gauss(y,1.586,.018)*t
 front=smooth(.020,.065,z)
 z2=z+.0015*gauss(x,0,.020)*gauss(y,1.687,.034)*front
 z2+=.0015*gauss(x,0,.035)*gauss(y,1.592,.022)*front
 return x2,y2,z2

def shirt_fit(p):
 x,y,z=p
 lower=1.-smooth(1.245,1.370,y)
 front=smooth(-.070,.060,z)
 drop=(.055+.060*front)*lower
 # Low hem widens a little toward the jeans, rather than narrowing into the hips.
 return x*(1.+.035*lower),y-drop,z*(1.+.025*lower)

def hair_fit(p):
 x,y,z=p
 t=max(0.,min(1.,(1.720-y)/.1577))
 lower=t**1.18
 y2=y-.245*lower
 # Keep the scalp close to the unchanged rig; drape the longer front lengths
 # over the shirt and the rear lengths behind the shoulders.
 side=smooth(.025,.080,abs(x))
 front=smooth(-.080,-.005,z)
 x2=x*(1.+.025*smooth(1.70,1.82,y))
 x2=x2*(1.-.12*lower)+math.copysign(.018*lower*side,x or 1.)
 z2=z+lower*(.145*front*side-.035*(1.-front))
 y2+=.0045*smooth(1.690,1.800,y)
 return x2,y2,z2

def fitted_vertex(v,fn):
 p=v[:3];q=fn(p);eps=1e-5;cols=[]
 for k in range(3):
  a=list(p);b=list(p);a[k]+=eps;b[k]-=eps
  cols.append(mul(sub(fn(a),fn(b)),.5/eps))
 cof=[cross(cols[1],cols[2]),cross(cols[2],cols[0]),cross(cols[0],cols[1])]
 det=dot(cols[0],cof[0]);require(det>1e-5,'Folded vertex deformation')
 normal=norm(tuple(sum(cof[j][k]*v[3+j] for j in range(3)) for k in range(3)))
 return (*q,*normal,*v[6:8])

def bounds(part):
 v=part['vertices'];return [[min(p[k] for p in v) for k in range(3)],
                           [max(p[k] for p in v) for k in range(3)]]
def rgba_uv_blob(part):return b''.join(struct.pack('<2f',*v[6:8]) for v in part['vertices'])

def rounded_rectangle(cx,cy,hw,hh,r,steps=8):
 pts=[]
 for x,y,begin in [(cx+hw-r,cy+hh-r,0),(cx-hw+r,cy+hh-r,90),
                    (cx-hw+r,cy-hh+r,180),(cx+hw-r,cy-hh+r,270)]:
  for i in range(steps):
   a=math.radians(begin+i*90/steps)
   px=x+r*math.cos(a);py=y+r*math.sin(a)
   pz=.0785-.009*(abs(px)/.068)**2
   pts.append((px,py,pz))
 return pts

def spectacles(include_lenses=False):
 vertices=[];indices=[]
 def tube(path,radius,closed=False,sides=8):
  start=len(vertices);n=len(path)
  for i,p in enumerate(path):
   pa=path[(i-1)%n] if closed or i>0 else p
   pb=path[(i+1)%n] if closed or i<n-1 else p
   tangent=norm(sub(pb,pa));u=norm(cross(tangent,(0.,0.,1.)))
   if abs(dot(tangent,(0.,0.,1.)))>.96:u=norm(cross(tangent,(0.,1.,0.)))
   v=norm(cross(tangent,u))
   for j in range(sides):
    a=2*math.pi*j/sides;normal=add(mul(u,math.cos(a)),mul(v,math.sin(a)))
    pt=add(p,mul(normal,radius))
    vertices.append((*pt,*normal,i/max(1,n-1),j/sides))
  for i in range(n if closed else n-1):
   nxt=(i+1)%n
   for j in range(sides):
    a=start+i*sides+j;b=start+nxt*sides+j;c=start+nxt*sides+(j+1)%sides;d=start+i*sides+(j+1)%sides
    tris=[(a,b,c),(a,c,d)]
    for tri in tris:
     pa,pb,pc=(vertices[k][:3] for k in tri)
     normal=tuple(sum(vertices[k][3+t] for k in tri) for t in range(3))
     if dot(cross(sub(pb,pa),sub(pc,pa)),normal)<0:tri=tri[::-1]
     indices.extend(tri)
 rims=[]
 for side in (-1,1):
  path=rounded_rectangle(side*.0345,1.693,.028,.0175,.0045)
  rims.append(path);tube(path,.00115,True)
 bridge=[(-.0065,1.699,.0785),(-.0045,1.703,.0805),(-.002,1.705,.0815),
         (0.,1.7055,.0818),(.002,1.705,.0815),(.0045,1.703,.0805),(.0065,1.699,.0785)]
 tube(bridge,.0011)
 for s in (-1,1):
  temple=[(s*.062,1.698,.070),(s*.070,1.698,.058),(s*.077,1.697,.030),
          (s*.081,1.697,-.006),(s*.081,1.695,-.033),(s*.079,1.683,-.058),
          (s*.077,1.677,-.064)]
  tube(temple,.00115)
  # Short nose-pad support. Metallic frame remains open across the pupils.
  tube([(s*.010,1.690,.078),(s*.009,1.686,.074),(s*.009,1.682,.073)],.0009)
 skin=struct.pack('<4H4f4H4f',22,0,0,0,1.,0.,0.,0.,0,0,0,0,0.,0.,0.,0.)*len(vertices)
 result=[dict(name='kayla_glasses_frame_skinned',material=MAT+'glasses_frame',vertices=vertices,
              skin_blob=skin,indices=indices,authored_accessory=True)]
 if include_lenses:
  vs=[];ix=[]
  for path in rims:
   cx=sum(p[0] for p in path)/len(path);cy=sum(p[1] for p in path)/len(path)
   for normal in ((0.,0.,1.),(0.,0.,-1.)):
    at=len(vs);c=(cx,cy,.0785-.009*(abs(cx)/.068)**2)
    vs.append((*c,*normal,.5,.5))
    for p in path:
     q=(cx+(p[0]-cx)*.963,cy+(p[1]-cy)*.947,p[2]-.0003)
     vs.append((*q,*normal,(q[0]-cx)/.056+.5,(q[1]-cy)/.035+.5))
    for k in range(len(path)):
     tri=(at,at+1+k,at+1+(k+1)%len(path))
     ix.extend(tri if normal[2]>0 else tri[::-1])
  skin=struct.pack('<4H4f4H4f',22,0,0,0,1.,0.,0.,0.,0,0,0,0,0.,0.,0.,0.)*len(vs)
  result.append(dict(name='kayla_glasses_lenses_skinned',material=MAT+'glasses_lens',vertices=vs,
                     skin_blob=skin,indices=ix,authored_accessory=True))
 return result

def build_parts(body_parts,hair_parts,include_lenses=False):
 result=[];checks=[]
 require(set(COVERED_BODY_SECTIONS).issubset({p['name'] for p in body_parts}),
         'Expected source torso sections are missing; recheck clothing coverage')
 for original in body_parts:
  if original['name'].startswith('hair_pixie_') or original['name'] in COVERED_BODY_SECTIONS:continue
  p=copy.deepcopy(original);p['material']=MAT+original['material'].rsplit('@',1)[1]
  fn=head_fit if p['name'] in ('face_skinned','face_details_skinned') else shirt_fit if p['name']=='shirt_casual_0_skinned' else None
  if fn:p['vertices']=[fitted_vertex(v,fn) for v in original['vertices']]
  require(rgba_uv_blob(p)==rgba_uv_blob(original),'UVs changed')
  require(p['skin_blob']==original['skin_blob'] and p['indices']==original['indices'],'Source skin/topology changed')
  checks.append({'part':p['name'],'source':'body','uv_preserved':True,'skin_preserved':True,
    'indices_preserved':True,'max_vertex_displacement_m':max(math.dist(a[:3],b[:3]) for a,b in zip(original['vertices'],p['vertices'])),
    'source_skin_sha256':sha(p['skin_blob']),'source_index_sha256':sha(struct.pack('<'+str(len(p['indices']))+'I',*p['indices']))})
  result.append(p)
 for original in hair_parts:
  p=copy.deepcopy(original);p['material']=MAT+'hair_kayla';p['name']='hair_kayla_long_skinned'
  p['vertices']=[fitted_vertex(v,hair_fit) for v in original['vertices']]
  require(rgba_uv_blob(p)==rgba_uv_blob(original) and p['skin_blob']==original['skin_blob'] and p['indices']==original['indices'],'Hair source attributes changed')
  checks.append({'part':p['name'],'source':'midlength_wavy','uv_preserved':True,'skin_preserved':True,
   'indices_preserved':True,'max_vertex_displacement_m':max(math.dist(a[:3],b[:3]) for a,b in zip(original['vertices'],p['vertices'])),
   'source_skin_sha256':sha(p['skin_blob']),'source_index_sha256':sha(struct.pack('<'+str(len(p['indices']))+'I',*p['indices']))})
  result.append(p)
 result.extend(spectacles(include_lenses))
 for p in result:
  require(len(p['skin_blob'])==48*len(p['vertices']),'Bad skin length')
  require(len(p['indices'])%3==0 and min(p['indices'])>=0 and max(p['indices'])<len(p['vertices']),'Bad mesh indices')
  for v in p['vertices']:require(all(math.isfinite(n) for n in v),'Nonfinite geometry')
  for s in struct.iter_unpack('<4H4f4H4f',p['skin_blob']):
   ids=(*s[:4],*s[8:12]);ws=(*s[4:8],*s[12:16])
   require(abs(sum(ws)-1)<.001 and all(0<=w<=1.00001 for w in ws),'Bad skin normalization')
   require(all(0<=j<71 for j,w in zip(ids,ws) if w>0),'Bad skin joint')
 return result,checks

def body_occlusion_report(assets,body_parts):
 """Record deliberate outfit section selection separately from retained topology."""
 excluded=[p for p in body_parts if p['name'] in COVERED_BODY_SECTIONS]
 report={'policy':'covered-torso-section-exclusion',
  'rationale':'The source wardrobe uses raw-body exclusion for this dressed outfit. '
              'Kayla omits only covered chest, stomach and hips; exposed neck, shoulders, '
              'forearms and hands remain, preserving the short-sleeve arm silhouette.',
  'source_repository':COVERAGE_REPOSITORY,
  'source_upper_bundle':'characters/wardrobe/UpperBody/female_casual_02_upperbody.ydd',
  'source_metadata_available':False,
  'excluded_sections':[{'name':p['name'],'vertices':len(p['vertices']),
                       'triangles':len(p['indices'])//3,
                       'source_skin_sha256':p['source_skin_sha256'],
                       'source_index_sha256':p['source_index_sha256']} for p in excluded],
  'retained_exposed_sections':['neck_skinned','skin_shoulders_skinned',
                              'skin_forearms_skinned','hands_skinned'],
  'retained_section_topology_unchanged':True,'runtime_visual_verified':False}
 path=assets/COVERAGE_REPOSITORY
 if path.is_file():
  data=path.read_bytes();catalog=json.loads(data)
  matches=[b for b in catalog.get('upperBundles',[]) if b.get('model')==report['source_upper_bundle']]
  require(len(matches)==1 and matches[0].get('coverage',{}).get('hiddenRawBody') is True,
          'Source wardrobe coverage policy changed; recheck the Kayla torso exclusion')
  report.update(source_metadata_available=True,source_repository_sha256=sha(data),
                source_coverage=matches[0]['coverage'])
 return report

def pack_container(kind,body,logical,content):
 from blake3 import blake3
 co=zlib.compressobj(9,wbits=-15);packed=co.compress(body)+co.flush()
 header=bytearray(64)
 struct.pack_into('<4sBBHHHIQQ',header,0,b'NEF8',2,6,kind,7,2,1,len(packed),len(body))
 header[32:64]=blake3(body).digest()
 meta={'schema':'newengine.asset.list_file.header_metadata','logical_path':logical,
       'content_kind':content,'authored_by':'NorthStar Kayla Character Build','entries':[]}
 return bytes(header)+json.dumps(meta,separators=(',',':')).encode()+packed

def pack_model(parts):
 strings=bytearray()
 def string(s):
  at=len(strings);strings.extend(s.encode()+b'\0');return at
 modelname=string('Kayla');chunks=[];nv=ni=0;lo=[math.inf]*3;hi=[-math.inf]*3
 for p in parts:
  name=string(p['name']);material=string(p['material']);a,b=bounds(p)
  for k in range(3):lo[k]=min(lo[k],a[k]);hi[k]=max(hi[k],b[k])
  vs=p['vertices'];inds=p['indices']
  chunk=struct.pack('<4I6f2I',name,material,len(vs),len(inds),*(a+b),1,48)
  chunk+=b''.join(struct.pack('<8f',*v) for v in vs)+p['skin_blob']
  chunk+=struct.pack('<'+str(len(inds))+'I',*inds)
  chunks.append(chunk);nv+=len(vs);ni+=len(inds)
 at=120+len(strings);body=bytearray(at);body[120:at]=strings
 body.extend(struct.pack('<II16f',len(parts),1,*BASIS))
 for c in chunks:body.extend(c)
 struct.pack_into('<IIQQQQ',body,0,4,1,40,120,len(strings),at)
 struct.pack_into('<I',body,40,modelname)
 struct.pack_into('<IIII',body,52,1,len(parts),nv,ni)
 struct.pack_into('<I6f',body,72,0xffffffff,*(lo+hi))
 struct.pack_into('<QQ',body,104,at,len(body)-at)
 return pack_container(2,bytes(body),PREFIX+'/models/kayla.ydd','ydd_skeletal')

def safe_write(path,data,previous=None):
 path.parent.mkdir(parents=True,exist_ok=True)
 if path.exists():
  old=path.read_bytes()
  if old==data:return
  require(previous and sha(old)==previous,'Refusing to replace unrelated file: '+str(path))
 pending=path.with_suffix(path.suffix+'.kayla_pending');pending.write_bytes(data);os.replace(pending,path)

def export_preview(parts,path):
 """Exact fitted native geometry in its authored coordinates for visual QA."""
 binary=bytearray();views=[];acc=[];meshes=[];mats=[];names={};nodes=[]
 def view(data,target,stride=None):
  while len(binary)%4:binary.append(0)
  item={'buffer':0,'byteOffset':len(binary),'byteLength':len(data),'target':target}
  if stride:item['byteStride']=stride
  binary.extend(data);views.append(item);return len(views)-1
 def accessor(v,typ,count,kind,offset=0,low=None,high=None):
  item={'bufferView':v,'byteOffset':offset,'componentType':typ,'count':count,'type':kind}
  if low is not None:item.update(min=low,max=high)
  acc.append(item);return len(acc)-1
 for p in parts:
  v=p['vertices'];a,b=bounds(p);vv=view(b''.join(struct.pack('<8f',*x) for x in v),34962,32)
  position=accessor(vv,5126,len(v),'VEC3',0,a,b);normal=accessor(vv,5126,len(v),'VEC3',12);uv=accessor(vv,5126,len(v),'VEC2',24)
  iv=view(struct.pack('<'+str(len(p['indices']))+'I',*p['indices']),34963)
  indices=accessor(iv,5125,len(p['indices']),'SCALAR')
  slot=p['material'].rsplit('@',1)[1]
  if slot not in names:
   color=[.68,.52,.43,1]
   if slot=='shirt_casual_0':color=[.035,.07,.16,1]
   elif slot=='hair_kayla':color=[.35,.13,.045,1]
   elif slot=='jeans':color=[.08,.16,.24,1]
   elif slot.startswith('sneakers'):color=[.16,.17,.18,1]
   elif slot.startswith('glasses'):color=[.08,.07,.065,1]
   names[slot]=len(mats);mats.append({'name':slot,'pbrMetallicRoughness':{'baseColorFactor':color,'metallicFactor':.4 if slot.startswith('glasses') else 0,'roughnessFactor':.45 if slot.startswith('glasses') else .75},'doubleSided':slot=='hair_kayla'})
  meshes.append({'name':p['name'],'primitives':[{'attributes':{'POSITION':position,'NORMAL':normal,'TEXCOORD_0':uv},'indices':indices,'material':names[slot]}]})
  nodes.append({'name':p['name'],'mesh':len(meshes)-1})
 doc={'asset':{'version':'2.0','generator':'NorthStar Kayla exact native geometry QA'},'scene':0,'scenes':[{'nodes':list(range(len(nodes)))}],
      'nodes':nodes,'meshes':meshes,'materials':mats,'accessors':acc,'bufferViews':views,'buffers':[{'byteLength':len(binary)}],
      'extras':{'previewKind':'exact_fitted_geometry_bind_pose','nativeSkeleton':'female_base.ymt','appearanceTexturesPending':True,'frontAxis':'+Z'}}
 js=json.dumps(doc,separators=(',',':')).encode();js+=b' '*((-len(js))%4);binary.extend(bytes((-len(binary))%4))
 data=struct.pack('<III',0x46546c67,2,28+len(js)+len(binary))+struct.pack('<II',len(js),0x4e4f534a)+js+struct.pack('<II',len(binary),0x004e4942)+binary
 path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)

def main():
 ap=argparse.ArgumentParser(description=__doc__)
 ap.add_argument('--engine-root',type=Path,default=Path.cwd());ap.add_argument('--local-inputs',type=Path)
 ap.add_argument('--preview-only',action='store_true');ap.add_argument('--include-lenses',action='store_true')
 args=ap.parse_args();root=args.engine_root.resolve();assets=root/'engine/northstarcpp/resources/sharedAssets'
 qa=root/'.northstarcpp/qa/kayla-character-build';source=args.local_inputs
 bpath=source/'female_casual_02.ydd' if source else assets/BODY
 hpath=source/'midlength_wavy.ydd' if source else assets/HAIR
 rpath=source/'female_base.ymt' if source else assets/RIG
 bd,bp=read_model(bpath,not args.preview_only);hd,hp=read_model(hpath,not args.preview_only);rd,rb=unpack(rpath,not args.preview_only)
 tree=ET.fromstring(rb);sk=tree if tree.tag=='Skeleton' else tree.find('./Skeleton');j=sk.findall('Joint')
 require(len(j)==71 and j[22].get('name')=='Head','Unexpected canonical skeleton')
 parts,checks=build_parts(bp,hp,args.include_lenses)
 report={'schema':'northstar.kayla.geometry.v1','character':'Kayla','fit':'conservative photo-guided artistic first pass',
  'source_body':BODY,'source_body_sha256':sha(bd),'source_hair':HAIR,'source_hair_sha256':sha(hd),
  'canonical_skeleton':RIG,'canonical_skeleton_sha256':sha(rd),'joint_count':71,'head_joint':22,
  'mesh_to_skeleton':BASIS,'fit_parameters':PARAMETERS,'source_integrity':checks,
  'source_integrity_scope':'Retained source sections; deliberate covered-body exclusions are listed in body_occlusion',
  'body_occlusion':body_occlusion_report(assets,bp),
  'original_assets_modified':False,'lenses_included':args.include_lenses,
  'hair_dynamics':'Rigid Head skinning base retained; hair_ section enrolls native secondary motion when enabled; runtime verification pending',
  'parts':[{'name':p['name'],'material':p['material'],'vertices':len(p['vertices']),
            'triangles':len(p['indices'])//3,'bounds':bounds(p)} for p in parts],
  'total_vertices':sum(len(p['vertices']) for p in parts),'total_triangles':sum(len(p['indices'])//3 for p in parts)}
 qa.mkdir(parents=True,exist_ok=True);export_preview(parts,qa/'kayla_geometry_preview.glb')
 if not args.preview_only:
  target=assets/PREFIX/'models/kayla.ydd';companion=target.with_suffix('.skeleton.ymt')
  rp=qa/'geometry_report.json';previous=json.loads(rp.read_text()) if rp.exists() else {}
  blob=pack_model(parts);rig=pack_container(struct.unpack_from('<H',rd,6)[0],rb,PREFIX+'/models/kayla.skeleton.ymt','skeleton')
  safe_write(target,blob,previous.get('output_model_sha256'));safe_write(companion,rig,previous.get('output_skeleton_sha256'))
  checkbytes,checkparts=read_model(target,True);_,rigbody=unpack(companion,True)
  require(rigbody==rb,'Skeleton hierarchy/bind transforms changed')
  require(len(checkparts)==len(parts),'Roundtrip part mismatch')
  for a,b in zip(parts,checkparts):
   require(a['skin_blob']==b['skin_blob'] and a['indices']==b['indices'] and rgba_uv_blob(a)==rgba_uv_blob(b),'Roundtrip skin/UV/topology mismatch')
  report.update(output_model=str(target),output_model_sha256=sha(blob),output_model_bytes=len(blob),
                output_skeleton=str(companion),output_skeleton_sha256=sha(rig),native_roundtrip_verified=True,
                skeleton_payload_exact_match=True)
 require(bpath.read_bytes()==bd and hpath.read_bytes()==hd and rpath.read_bytes()==rd,'Original source changed during build')
 (qa/'geometry_report.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
 print(json.dumps({k:report[k] for k in ('total_vertices','total_triangles','joint_count','lenses_included','original_assets_modified')}))

if __name__=='__main__':main()

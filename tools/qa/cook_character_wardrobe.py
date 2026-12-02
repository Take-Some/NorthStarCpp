#!/usr/bin/env python3
"""Cook independent wardrobe items from existing native, source-backed YDD.
Preserve vertex/index/skin bytes, material references and bind basis exactly.
No source game modifications; generated accessory combinations are not authored outfits.
"""
from pathlib import Path
import struct,json,zlib,hashlib,itertools,os,xml.etree.ElementTree as ET
from blake3 import blake3
from tools.qa.build_native_female_character import pack_listfile
from tools.qa.import_cp77_humanoid_rigs import decode
from tools.qa.wardrobe_geometry import collision,body_mask
from tools.dev.generate_wardrobe_catalog import write_catalog_sdk
ROOT=Path(__file__).resolve().parents[2]
SH=ROOT/"engine/northstarcpp/resources/sharedAssets"
DEST="characters/wardrobe"
def read(path):
 p=SH/path;data=p.read_bytes()
 if data[:4]!=b"NEF8" or struct.unpack_from("<H",data,6)[0]!=2:raise ValueError(path)
 n,size=struct.unpack_from("<QQ",data,16);b=zlib.decompress(data[-n:],-15)
 assert len(b)==size and blake3(b).digest()==data[32:64],path
 ver,_,_,so,sl,off=struct.unpack_from("<IIQQQQ",b)
 assert ver==4 and so==120 and so+sl==off,path
 def string(i):return b[so+i:b.index(0,so+i,so+sl)].decode()
 count,sk,*basis=struct.unpack_from("<II16f",b,off);assert sk==1
 cursor=off+72;parts=[]
 for _ in range(count):
  no,mo,nv,ni,*tail=struct.unpack_from("<4I6f2I",b,cursor)
  assert tail[6:]==[1,48] and nv and ni and ni%3==0
  end=cursor+48+nv*80+ni*4
  name,mat=string(no),string(mo)
  assert end<=len(b) and (SH/mat.split("@")[0]).is_file(),(path,name,mat)
  assert max(struct.unpack_from("<"+str(ni)+"I",b,cursor+48+nv*80))<nv
  parts.append((name,mat,nv,ni,tail[:6],b[cursor+48:end]))
  cursor=end
 assert cursor==len(b),path
 rig=p.with_suffix(".skeleton.ymt").read_bytes()
 return basis,rig,parts
def rig_signature(raw):
 return [tuple(sorted(j.attrib.items())) for j in decode(raw).findall("./Skeleton/Joint")]
def save(path,data):
 p=SH/path;p.parent.mkdir(parents=True,exist_ok=True)
 if p.exists() and p.read_bytes()==data:return
 tmp=p.with_suffix(p.suffix+".pending");tmp.write_bytes(data);os.replace(tmp,p)
def emit(id,category,parts,basis,rig,source,rig_id="female_base",candidate=False,**meta):
 assert parts and len({x[0] for x in parts})==len(parts)
 path=f"{DEST}/{category}/{id}.ydd"
 strings=bytearray()
 def st(x):
  i=len(strings);strings.extend(x.encode()+b"\0");return i
 root=st(id);entries=[]
 for name,mat,nv,ni,bounds,payload in parts:
  entries.append(struct.pack("<4I6f2I",st(name),st(mat),nv,ni,*bounds,1,48)+payload)
 off=120+len(strings);b=bytearray(off);b[120:]=strings
 b.extend(struct.pack("<II16f",len(parts),1,*basis))
 for e in entries:b.extend(e)
 struct.pack_into("<IIQQQQ",b,0,4,1,40,120,len(strings),off)
 struct.pack_into("<I",b,40,root)
 nv=sum(p[2] for p in parts);ni=sum(p[3] for p in parts)
 struct.pack_into("<IIII",b,52,1,len(parts),nv,ni)
 bounds=[min(p[4][i] for p in parts) for i in range(3)]+[max(p[4][i] for p in parts) for i in range(3,6)]
 struct.pack_into("<I6f",b,72,0xffffffff,*bounds)
 struct.pack_into("<QQ",b,104,off,len(b)-off)
 save(path,pack_listfile(2,bytes(b),path,"ydd_skeletal"))
 save(path.replace(".ydd",".skeleton.ymt"),rig)
 # Verify the produced package is byte-equivalent to all selected source sections.
 b2,r2,p2=read(path);assert b2==basis and r2==rig and p2==parts
 return dict(id=id,category=category,model=path,rig=rig_id,candidate=candidate,source=source,sections=[p[0] for p in parts],vertices=nv,triangles=ni//3,sha256=hashlib.sha256((SH/path).read_bytes()).hexdigest(),**meta)
def match(name,slot):
 p=name.startswith
 if slot=="Head":return p(("head","face","neck"))
 if slot=="Hair":return p("hair")
 if slot=="UpperBody":return p(("upper_exposed_skin_","outfit","sweater","vest","shirt","torso","jacket","hands","arms")) or (p("upper") and not p("upper_skin_"))
 if slot=="LowerBody":return p(("legwear","pants","jeans","skirt","lower"))
 if slot=="Footwear":return p(("footwear","sneakers","boots","shoes"))
 return p(("accessory","glasses","hat","necklace","bag"))
def male_diversity_items():
 path=SH/(DEST+"/materials/male_diversity/import.json")
 if not path.is_file():return []
 basis,rig,_=read(DEST+"/Head/male_coverage_head.ydd")
 result=[]
 for x in json.loads(path.read_text("utf8"))["items"]:
  b,r,parts=read(x["model"])
  assert b==basis and rig_signature(r)==rig_signature(rig)
  assert x["rig"]=="male_base_deformation_driven" and x["candidate"] is True
  assert hashlib.sha256((SH/x["model"]).read_bytes()).hexdigest()==x["sha256"]
  assert x["category"] in ("Head","Hair") and all(match(p[0],x["category"]) for p in parts)
  result.append({k:v for k,v in x.items() if k!="sourceParts"})
 assert len({x["id"] for x in result})==len(result)
 return result
def female_face_detail_items():
 path=SH/(DEST+"/materials/female_face_detail/import.json")
 if not path.is_file():return []
 basis,rig,_=read(DEST+"/Head/female_urban_01_head.ydd")
 result=[]
 for x in json.loads(path.read_text("utf8"))["items"]:
  b,r,parts=read(x["model"])
  assert b==basis and rig_signature(r)==rig_signature(rig)
  assert x["rig"]=="female_base" and x["candidate"] is True and x["category"]=="Head"
  assert hashlib.sha256((SH/x["model"]).read_bytes()).hexdigest()==x["sha256"]
  assert all(match(p[0],"Head") for p in parts)
  assert {"face_eyes_skinned","face_eyelashes_skinned","face_oral_skinned","neck_skinned"}.issubset(x["sections"])
  result.append(x)
 assert len({x["id"] for x in result})==len(result)
 return result
def female_hair_detail_items():
 path=SH/(DEST+"/materials/female_hair_detail/import.json")
 if not path.is_file():return []
 basis,rig,_=read(DEST+"/Hair/female_casual_02_hair.ydd")
 result=[]
 for x in json.loads(path.read_text("utf8"))["items"]:
  b,r,parts=read(x["model"])
  assert b==basis and rig_signature(r)==rig_signature(rig)
  assert x["rig"]=="female_base" and x["candidate"] is True and x["category"]=="Hair"
  assert hashlib.sha256((SH/x["model"]).read_bytes()).hexdigest()==x["sha256"]
  assert all(match(p[0],"Hair") for p in parts)
  result.append(x)
 assert len({x["id"] for x in result})==len(result)
 return result
def mass_appearance_qa_items():
 path=SH/(DEST+"/materials/mass_import_v2_qa/import.json")
 if not path.is_file():return []
 import_meta=json.loads(path.read_text("utf8"))
 assert import_meta["schema"]=="northstar.wardrobe.mass_import_qa.v1"
 assert import_meta["visualCombinationApproval"] is False
 original_bases={
  "female_base":read(DEST+"/Hair/female_casual_02_hair.ydd"),
  "male_base_deformation_driven":read(DEST+"/Head/male_coverage_head.ydd"),
 }
 result=[]
 for item in import_meta["items"]:
  assert item["candidate"] is True and item["nativeVisualAccepted"] is False
  assert item["id"].startswith("cp77_") and item["category"] in ("Hair","LowerBody","Footwear","Outerwear","UpperBody")
  assert item["rig"] in original_bases
  assert item["model"].startswith(DEST+"/"+item["category"]+"/")
  basis,rig,parts=read(item["model"])
  baseline_basis,baseline_rig,_=original_bases[item["rig"]]
  assert basis==baseline_basis and rig_signature(rig)==rig_signature(baseline_rig)
  assert hashlib.sha256((SH/item["model"]).read_bytes()).hexdigest()==item["sha256"]
  assert sum(x[2] for x in parts)==item["vertices"]
  assert sum(x[3]//3 for x in parts)==item["triangles"]
  result.append(item)
 assert len({i["id"] for i in result})==len(result)
 return result

def recovered_hair_profiles():
 path=SH/(DEST+"/materials/hair_profiles/catalog.json")
 if not path.is_file():return []
 meta=json.loads(path.read_text("utf8"))
 assert meta["schema"]=="northstar.wardrobe.hair_profiles.v1"
 assert meta["red4ShaderParity"] is False
 assert (SH/(DEST+"/materials/hair_profiles/profiles.ymat")).is_file()
 assert (SH/(DEST+"/materials/hair_profiles/profiles.ytd")).is_file()
 profiles=meta["profiles"]
 assert len({p["id"] for p in profiles})==len(profiles)
 assert all(p["candidate"] and not p["runtimeSelectable"] for p in profiles)
 return profiles

def write_catalog(catalog):
 write_catalog_sdk(SH/"api",catalog)
 save(f"{DEST}/repository.json",(json.dumps(catalog,indent=2)+"\n").encode())
def main():
 items=[];bundles=[];bases=[];reference=None;upper_bundles=[];layers=[]
 variants=SH/"characters/humanoid/variants"
 for f in sorted(variants.glob("female*/assembly.json")):
  j=json.loads(f.read_text(encoding="utf8"));slug=j["id"];src=j["runtimeModel"]
  prefab=f"prefabs/characters/{slug}.nprefab"
  if not (SH/prefab).is_file():continue
  basis,rig,parts=read(src)
  signature=rig_signature(rig)
  if reference is None:reference=(basis,signature)
  assert (basis,signature)==reference,slug
  bases.append(dict(id=slug,prefab=prefab,model=src,rig="female_base"))
  for slot in ("Head","Hair","UpperBody","LowerBody","Footwear"):
   selected=[p for p in parts if match(p[0],slot)]
   item=emit(slug+"_"+slot.lower(),slot,selected,basis,rig,[src],style=slug.split("_")[1],
       hairFit="short" if slot=="Hair" and all("pixie" in p[0] for p in selected) else "unknown")
   items.append(item)
   if slot in ("LowerBody","Footwear"):
    profile=SH/(src+".endorphin")
    if profile.is_file():
     lines=profile.read_text("utf8").splitlines()
     # Bind only the authored sections actually present in this isolated YDD.
     # Boot fit is explicitly opted in by the original profile.
     fit=[l for l in lines if l.startswith("skin_fit ") and l.split(" ",1)[1] in item["sections"]]
     if fit:
      base=[l for l in lines if not l.startswith("skin_fit ")]
      save(item["model"]+".endorphin",("\n".join(base+fit)+"\n").encode("utf8"))
  upper=next(x for x in items if x["id"]==slug+"_upperbody")
  inside=[p for p in parts if p[0].startswith(("shirt","sweater"))]
  outside=[p for p in parts if p[0].startswith(("jacket","vest"))]
  skin=[p for p in parts if p[0].startswith(("hands","upper_exposed_skin_"))]
  inner=emit(slug+"_inner","InnerTop",inside,basis,rig,[src],style=slug.split("_")[1])
  items.append(inner)
  outer=None
  if outside:
   outer=emit(slug+"_outer","Outerwear",outside,basis,rig,[src],style=slug.split("_")[1])
   items.append(outer)
  layers.append((inner,outer,inside,outside,skin,basis,rig,src))
  upper_bundles.append(dict(model=upper["model"],rig="female_base",inner=inner["id"],outer=outer["id"] if outer else None,
   candidate=False,coverage={"policy":"source-verified-section-selection","visibleSkin":[p[0] for p in skin],"hiddenRawBody":True}))
 # Cross-layer cooking, not hand-authored outfit presets. Only jacket/shirt
 # families are mixed; the sweater/vest pairing remains source-authored.
 for inn,_,ip,_,skin,basis,rig,src in layers:
  for other,out,_,op,_,_,_,other_src in layers:
   if not out or inn["id"]==other["id"]:continue
   if not all(p[0].startswith("shirt") for p in ip) or not all(p[0].startswith("jacket") for p in op):continue
   # Keep only source hand sections; raw torso/limb fragments stay hidden.
   visible=[p for p in skin if p[0].startswith("hands")]
   id="layer_"+inn["id"]+"__"+out["id"]
   result=emit(id,"UpperLayers",visible+ip+op,basis,rig,[src,other_src],candidate=True)
   audit=collision(ip,op)
   masks=body_mask(skin,ip+op)
   print("LAYER_GEOMETRY",id,audit["intersectionPairs"],sum(x["hidden"] for x in masks),flush=True)
   upper_bundles.append(dict(model=result["model"],rig="female_base",inner=inn["id"],outer=out["id"],candidate=True,collision=audit,bodyMasks=masks,
       coverage={"policy":"conservative-section-mask","visibleSkin":[p[0] for p in visible],"hiddenRawBody":True}))
 # Independent original accessories, not the previous manually assembled sets.
 ac=json.loads((SH/"characters/accessories/catalog.json").read_text(encoding="utf8"))["sets"]
 components={}
 for id,v in sorted(ac.items()):
  if len(v["components"])!=1:continue
  part=v["components"][0];category={"cap_player":"Headwear","goggles_nomad":"Eyewear","necklace_valentino":"Neckwear","scarf_rogue":"Neckwear"}[part]
  basis,rig,parts=read(v["model"]);assert (basis,rig_signature(rig))==reference
  item=emit(part,category,parts,basis,rig,[v["model"]],requiresHairFit="short" if category=="Headwear" else "")
  items.append(item);components[part]=(item,parts)
 # One hat, one eyewear, one neck item; scarf and necklace mutually exclusive.
 for hat,eye,neck in itertools.product([None,"cap_player"],[None,"goggles_nomad"],[None,"necklace_valentino","scarf_rogue"]):
  ids=sorted(x for x in (hat,eye,neck) if x)
  if not ids:continue
  parts=[p for x in ids for p in components[x][1]]
  bundles.append(emit("combo_"+"_".join(ids),"Accessories",parts,basis,rig,[components[x][0]["model"] for x in ids],components=ids))
 # Inventory candidate independent garments; keep incomplete materials out of generator.
 g=json.loads((SH/"characters/garments/catalog.json").read_text(encoding="utf8"))
 for id,v in sorted(g["garments"].items()):
  status=g["visualApproval"][id]
  if status!="candidate":continue
  basis,rig,parts=read(v["model"]);assert (basis,rig_signature(rig))==reference
  selected=[p for p in parts if match(p[0],"UpperBody")]
  if not selected:continue
  # Some garments omit hands. Reuse original matching hands, not a full outfit.
  if not any(p[0].startswith("hands") for p in selected):
   _,_,base_parts=read(bases[0]["model"]);selected+= [p for p in base_parts if p[0].startswith("hands")]
  items.append(emit(id,"UpperBody",selected,basis,rig,[v["model"],bases[0]["model"]],candidate=True,style="casual",hairFit="unknown"))
 # Extended male rig: isolate only source-backed parts, never mix 71/187 bone rigs.
 male_rig="male_base_deformation_driven"
 male_prefix="characters/humanoid/variants/"
 male_models=[male_prefix+n+"/models/"+n+".ydd" for n in ("male_urban_01_coverage","male_urban_01_deformation_driven")]
 mb,mr,mp=read(male_models[0]);assert len(rig_signature(mr))==187
 male_graph="characters/humanoid/male_base/animations/wardrobe_locomotion.nagraph.xml"
 root=ET.Element("AnimationGraph",schema="1",initial="locomotion");params=ET.SubElement(root,"Parameters")
 actions={"upstairs":"walk_upstairs","downstairs":"walk_downstairs","start":"walk_start","stop":"walk_stop","left":"turn_left","right":"turn_right"}
 for key in ["speed",*actions]:ET.SubElement(params,"Float",name=key,default="0")
 states=ET.SubElement(root,"States");blend=ET.SubElement(ET.SubElement(states,"State",name="locomotion",sync="gait"),"Blend1D",parameter="speed")
 def clip(name):
  p="characters/humanoid/male_base/animations/"+name+".ycd";assert (SH/p).is_file();return p+"@"+name
 for speed,name in ((0,"idle"),(1.48,"walk"),(2.95,"run"),(4.44,"run")):ET.SubElement(blend,"Point",at=str(speed),ref=clip(name))
 transitions=ET.SubElement(root,"Transitions")
 for key,name in actions.items():
  ET.SubElement(ET.SubElement(states,"State",name=key),"Clip",ref=clip(name))
  for f,t,op,v in (("locomotion",key,"ge","0.5"),(key,"locomotion","le","0.1")):
   ET.SubElement(transitions,"Transition",**{"from":f,"to":t,"parameter":key,"op":op,"value":v,"fade":"0.18"})
 ET.indent(root);save(male_graph,ET.tostring(root,encoding="utf8",xml_declaration=True)+b"\n")
 bases.append(dict(id="male_urban_01_coverage",prefab="prefabs/characters/male_urban_01_coverage_qa.nprefab",model=male_models[0],rig=male_rig,candidate=True,allowBald=True,graph=male_graph,actions=list(actions)))
 for slot in ("Head","LowerBody","Footwear"):
  items.append(emit("male_coverage_"+slot.lower(),slot,[p for p in mp if match(p[0],slot)],mb,mr,[male_models[0]],rig_id=male_rig,candidate=True))
 for n,src in zip(("basic_tshirt","short_tshirt"),male_models):
  b,r,parts=read(src);assert b==mb and rig_signature(r)==rig_signature(mr)
  # Keep skin authored for the respective shirt, except the previously
  # rejected exposed waist patch. This is still a visual QA candidate.
  selected=[p for p in parts if match(p[0],"UpperBody") and p[0]!="upper_exposed_skin_waist"]
  items.append(emit("male_"+n,"UpperBody",selected,b,r,[src],rig_id=male_rig,candidate=True,
     coverage={"policy":"source-exposed-sections","visibleSkin":[p[0] for p in selected if p[0].startswith("upper_exposed_skin_")]}))
 hair_import=SH/(DEST+"/materials/male_hair/import.json")
 if hair_import.is_file():
  for item in json.loads(hair_import.read_text("utf8"))["items"]:
   b,r,p=read(item["model"])
   assert b==mb and rig_signature(r)==rig_signature(mr)
   assert hashlib.sha256((SH/item["model"]).read_bytes()).hexdigest()==item["sha256"]
   items.append({k:v for k,v in item.items() if k!="parts"})
 items.extend(male_diversity_items())
 items.extend(female_face_detail_items())
 items.extend(female_hair_detail_items())
 items.extend(mass_appearance_qa_items())
 catalog=dict(schema="northstar.character.wardrobe.repository.v3",items=items,bundles=bundles,bases=bases,upperBundles=upper_bundles,hairProfiles=recovered_hair_profiles(),
  compatibility={"rig":"exact skeleton and mesh basis","headwear":"short pixie only; visual QA pending","neckwear":"mutually exclusive","nativeSlots":6},
  excluded=[k for k,v in g["visualApproval"].items() if v!="candidate"],visualCombinationApproval=False)
 write_catalog(catalog)
 print("WARDROBE PASS",len(items),"independent items",len(bundles),"automatic accessory bundles",len(bases),"base prefabs")
 print({c:sum(x["category"]==c for x in items) for c in sorted({x["category"] for x in items})})
if __name__=="__main__":main()

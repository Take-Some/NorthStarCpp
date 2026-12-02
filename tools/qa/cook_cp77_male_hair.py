#!/usr/bin/env python3
"""Original male hair cards/caps: bake RED4 texture/profile to masked PBR."""
from pathlib import Path
import json,struct,zlib,subprocess,hashlib,xml.etree.ElementTree as ET
from tools.qa import build_female_urban_hd as hd
from tools.qa import build_cp77_distinct_hd_npcs as mat
from tools.qa import cook_character_wardrobe as w
from tools.qa.build_cp77_male_urban import male_extra_joint
SRC=w.ROOT.parent/"TMP/CP77MalePopulation"
DEP=SRC/"hair_dependencies"
STAGE=DEP/"native"
RIG=w.SH/"characters/humanoid/skeletons/male_base_deformation_driven.ymt"
PREFIX="characters/wardrobe/materials/male_hair"
def exact(root,name):
 p=list(root.rglob(name));assert len(p)==1,(name,len(p));return p[0]
def gray(name,size):
 p=exact(DEP/"png",name+".png")
 b=subprocess.check_output([str(mat.MAGICK),str(p),"-channel","R","-separate","+channel","-resize",f"{size}x{size}!","-depth","8","gray:-"])
 assert len(b)==size*size,(name,len(b));return b
def png(path,n,pixels):
 def c(k,d):return struct.pack(">I",len(d))+k+d+struct.pack(">I",zlib.crc32(k+d))
 data=b"".join(b"\0"+pixels[i*n*4:(i+1)*n*4] for i in range(n))
 path.write_bytes(b"\x89PNG\r\n\x1a\n"+c(b"IHDR",struct.pack(">IIBBBBB",n,n,8,6,0,0,0))+c(b"IDAT",zlib.compress(data,6))+c(b"IEND",b""))
def lut(entries):
 e=sorted((x["value"],tuple(x["color"][k] for k in ("Red","Green","Blue"))) for x in entries)
 result=[]
 for i in range(256):
  x=i/255;a,b=e[0],e[-1]
  for l,r in zip(e,e[1:]):
   if l[0]<=x<=r[0]:a,b=l,r;break
  t=max(0,min(1,(x-a[0])/max(1.e-9,b[0]-a[0])))
  result.append(tuple(round(y+(z-y)*t) for y,z in zip(a[1],b[1])))
 return result
def main():
 STAGE.mkdir(exist_ok=True)
 profile=json.loads(exact(DEP,"blonde_platinum.hp.json").read_text("utf-8-sig"))["Data"]["RootChunk"]
 roots=lut(profile["gradientEntriesRootToTip"]);ids=lut(profile["gradientEntriesID"])
 n=1024;alpha=gray("hh_long01_alpha01_r",n);gradient=gray("hh_long01_grad01_r",n);strand=gray("hh_long01_id01_r",n)
 colors=[[bytes(round(roots[g][k]*ids[s][k]/255) for k in range(3)) for s in range(256)] for g in range(256)]
 card=bytearray(n*n*4)
 for i,(a,g,s) in enumerate(zip(alpha,gradient,strand)):card[i*4:i*4+4]=colors[g][s]+bytes([a])
 png(STAGE/"cards.png",n,card)
 ramp=subprocess.check_output([str(mat.MAGICK),str(exact(DEP/"png","hh_cap_grad__blonde_platinum.png")),"-resize","256x1!","-alpha","off","-depth","8","rgb:-"])
 assert len(ramp)==768
 entries={}
 for slug,stem,mask in (("pompadour","hh_025_ma__pompadour","masktga"),("scavenger","hh_027_ma__scavenger","mask")):
  d=gray(stem+"_cap_d02",n);a=gray(stem+"_cap_"+mask,n);pixels=bytearray(n*n*4)
  for i,(v,opacity) in enumerate(zip(d,a)):pixels[i*4:i*4+4]=ramp[v*3:v*3+3]+bytes([opacity])
  png(STAGE/(slug+"_cap.png"),n,pixels);entries[slug]=stem
 from tools.qa.cook_cp77_hair_flow import cook as cook_flow
 flow_ref=cook_flow()
 root=ET.Element("YmatMaterialLibrary",version="2",schema="northstarcpp.ymat.material_library.v2")
 for role in ("cards","pompadour_cap","scavenger_cap"):
  m=ET.SubElement(root,"Material",name=role,shader="pbr.hair" if role=="cards" else "pbr.default")
  ET.SubElement(m,"Surface",blend="masked",two_sided="true",alpha_cutoff="0.20")
  tex=ET.SubElement(m,"Textures");ET.SubElement(tex,"Texture",slot="base_color",ref=PREFIX+"/hair.ytd@"+role)
  if role=="cards":ET.SubElement(tex,"Texture",slot="hair_flow",ref=flow_ref)
  params=ET.SubElement(m,"Params")
  for name,typ,value in (("base_color","color","1,1,1,1"),("roughness","float","0.42"),("metallic","float","0")):ET.SubElement(params,"Param",name=name,type=typ,value=value)
 ET.indent(root);xml=STAGE/"hair.ymat.xml";xml.write_bytes(ET.tostring(root,encoding="utf8",xml_declaration=True))
 ym=STAGE/"hair.ymat";yt=STAGE/"hair.ytd"
 mat.run([mat.YMAT,"pack","--input",xml,"--output",ym,"--force"]);mat.run([mat.YMAT,"verify","--input",ym])
 ytd=w.ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.exe"
 cmd=[ytd,"pack"]
 for role in ("cards","pompadour_cap","scavenger_cap"):cmd+=["--texture",role+"="+str(STAGE/(role+".png"))]
 mat.run(cmd+["--output",yt],timeout=90);mat.run([ytd,"validate","--input",yt])
 for f in (xml,ym,yt):mat.install(f,w.SH/PREFIX/f.name)
 hd.RIG=RIG;hd.MATERIAL_BASE=PREFIX+"/hair.ymat@"
 _,native,world=hd.target_skeleton(187)
 report=[]
 for slug,stem in entries.items():
  glb=SRC/"raw"/(stem+".glb")
  parts=hd.read_source_glb(glb,("hair_cards","hair_cap"),native,world,extra_joint_mapper=male_extra_joint,bind_tolerance=.003)
  for i,p in enumerate(parts):p.slot="cards" if i==0 else slug+"_cap";p.name="hair_"+slug+("_cards" if i==0 else "_cap")
  id="male_"+slug;hd.PREFIX="characters/wardrobe/Hair"
  model,meta=hd.pack(parts,id,joint_count=187)
  path="characters/wardrobe/Hair/"+id+".ydd"
  w.save(path,model);w.save(path.replace(".ydd",".skeleton.ymt"),RIG.read_bytes())
  b,r,sections=w.read(path);assert len(sections)==2 and len(w.rig_signature(r))==187
  report.append(dict(id=id,category="Hair",model=path,rig="male_base_deformation_driven",candidate=True,source=[str(glb.relative_to(SRC))],sections=[p[0] for p in sections],vertices=sum(p[2] for p in sections),triangles=sum(p[3]//3 for p in sections),sha256=hashlib.sha256(model).hexdigest(),hairFit="unknown",materialApproximation="source profile baked masked PBR",parts=meta))
 result={"schema":"northstar.male.hair.import.v1","items":report,"dependencies":[{"name":p.name,"sha256":hashlib.sha256(p.read_bytes()).hexdigest()} for p in sorted(DEP.rglob("*.xbm"))],"sourceProfile":"blonde_platinum.hp","red4ShaderParity":False,"strandPhysics":False}
 w.save(PREFIX+"/import.json",(json.dumps(result,indent=2)+"\n").encode())
 print("MALE_HAIR_COOK_PASS",[(x["id"],x["vertices"],x["triangles"]) for x in report])
if __name__=="__main__":main()

#!/usr/bin/env python3
"""Build source-backed native HD PBR textures; RED4 multilayer parity not claimed."""
from pathlib import Path
import json,math,struct,shutil,subprocess,xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
VAR=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/humanoid/variants/female_urban_01"
HD=VAR/"source/high_definition"
SOURCE=HD/"textures"
CONFIG=HD/"material_source"
SKIN=VAR/"source/original_01_ca_pale"
HAIR=VAR/"source/hair"
STAGE=ROOT.parent/"TMP/FemaleUrbanHD"
OUT=STAGE/"textures"
MAGICK=ROOT.parent/"Tools/toolbelt/third_party/imagemagick/bin/magick.exe"
YTD=ROOT.parent/"Tools/toolbelt/first_party/northstar/ytd_packer/bin/northstar-ytd-packer.cmd"
YMAT=ROOT.parent/"Tools/northstar-ymat-packer.exe"
PREFIX="characters/humanoid/variants/female_urban_01/"
TEX=PREFIX+"textures/hd_appearance.ytd@"
OUTPUTS={}
GARMENTS={
 "sweater":("cotton_shirt_neon_02_30","ml_t1_024_wa_tshirt__sweater",0,
  "cotton_shirt_clean_02_30_d","t2_001_wa_sweater__rogue_n01",
  "cotton_shirt_clean_02_30_r",1024,8),
 "vest":("denim_clean_01_30","vest_denim",0,
  "denim_clean_01_30_d","t2_021_ma_vest__denim_n01",
  "denim_clean_01_30_r",2048,5),
 "jeans":("denim_clean_01_30","ml_l1_012_wa_pants__jeans_tight",5,
  "denim_clean_01_30_d","l1_012_wa_pants__jeans_tight_n01",
  "denim_clean_01_30_r",2048,4),
 "shoes":("leather_holes_01_30","ml_s1_068_ma_shoe__sneakers",0,
  "leather_standard_clean_01_30_d","s1_068_ma_shoe__sneakers_n01",
  None,1024,7)
}
def run(*params,timeout=100):
 p=subprocess.run([str(MAGICK),*map(str,params)],
   capture_output=True,text=True,timeout=timeout)
 if p.returncode:raise RuntimeError("ImageMagick: "+p.stderr[-1200:])

def record(slot,file,linear):
 if not file.exists():raise FileNotFoundError(file)
 OUTPUTS[slot]={"file":file,"linear":linear}

def copy_image(src,slot,linear):
 dst=OUT/(slot+".png")
 if not src.is_file():raise FileNotFoundError(src)
 shutil.copy2(src,dst)
 record(slot,dst,linear)

def fix_normal(src,slot):
 if not src.is_file():raise FileNotFoundError(src)
 dst=OUT/(slot+".png")
 run(src,"-channel","B","-fx",
  "0.5+0.5*sqrt(max(0,1-(2*u.r-1)*(2*u.r-1)-(2*u.g-1)*(2*u.g-1)))",
  "+channel","-define","png:color-type=6",dst)
 record(slot,dst,True)

def tint_of(template,setup,index):
 s=json.loads((CONFIG/(setup+".mlsetup.json")).read_text("utf-8-sig"))
 t=json.loads((CONFIG/(template+".mltemplate.json")).read_text("utf-8-sig"))
 l=s["Data"]["RootChunk"]["layers"][index]
 ref=l["material"]["DepotPath"]["$value"].lower()
 if not ref.endswith(template+".mltemplate"):
  raise ValueError("RED4 template does not match selected setup layer: "+ref)
 key=l["colorScale"]["$value"]
 data=[v["v"]["Elements"] for v in t["Data"]["RootChunk"]["overrides"]["colorScale"]
       if v["n"]["$value"]==key]
 if len(data)!=1:raise ValueError("ColorScale unresolved: "+key)
 rgb=tuple(float(v) for v in data[0])
 if not all(math.isfinite(v) and 0<=v<=1 for v in rgb):
  raise ValueError("Invalid RGB from original MLTemplate")
 return rgb, key, l.get("matTile")

def bake_tile(source,slot,size,repeats,tint=None):
 if not source.is_file():raise FileNotFoundError(source)
 tile=OUT/(slot+"_tile.png")
 result=OUT/(slot+".png")
 px=round(size/repeats)
 run(source,"-resize",f"{px}x{px}!","-define","png:color-type=6",tile)
 args=["-size",f"{size}x{size}","tile:"+str(tile)]
 if tint:
  for channel,v in zip("RGB",tint):
   args+=["-channel",channel,"-evaluate","Multiply",format(v,".9g")]
 args+=["+channel","-alpha","on","-define","png:color-type=6",result]
 run(*args,timeout=140)
 tile.unlink()
 record(slot,result,slot.endswith("_roughness"))

def xml_materials():
 root=ET.Element("YmatMaterialLibrary",{
  "version":"2","schema":"northstarcpp.ymat.material_library.v2"})
 roles=[
  ("neck","body"),("hands","body"),("face","face"),("face_details","face"),
  ("sweater_body","sweater"),("sweater_sleeves","sweater"),
  ("sweater_trim","sweater"),("vest_body","vest"),("vest_trim","vest"),
  ("jeans","jeans"),("sneakers_body","shoes"),("sneakers_details","shoes"),
  ("hair","hair")]
 for name,group in roles:
  hair=group=="hair"
  item=ET.SubElement(root,"Material",{"name":name,"shader":"pbr.default"})
  ET.SubElement(item,"Surface",{
   "blend":"masked" if hair else "opaque",
   "two_sided":"true" if hair else "false",
   "alpha_cutoff":"0.20" if hair else "0"})
  textures=ET.SubElement(item,"Textures")
  ET.SubElement(textures,"Texture",{"slot":"base_color",
                                  "ref":TEX+group+"_albedo"})
  if not hair:
   ET.SubElement(textures,"Texture",{"slot":"normal",
                                   "ref":TEX+group+"_normal"})
   if group!="shoes":
    ET.SubElement(textures,"Texture",{"slot":"roughness",
                                    "ref":TEX+group+"_roughness"})
  params=ET.SubElement(item,"Params")
  for param,kind,value in (("base_color","color","1,1,1,1"),
                            ("roughness","float","0.45" if hair else "0.72"),
                            ("metallic","float","0")):
   ET.SubElement(params,"Param",{"name":param,"type":kind,"value":value})
 ET.indent(root,space="  ")
 src=STAGE/"hd_appearance.ymat.xml"
 src.write_bytes(ET.tostring(root,encoding="utf-8",xml_declaration=True))
 packed=STAGE/"hd_appearance.ymat"
 subprocess.run([str(YMAT),"pack","--input",str(src),
   "--output",str(packed),"--force"],check=True,timeout=30)
 return packed

def main():
 OUT.mkdir(parents=True,exist_ok=True)
 copy_image(SKIN/"albedo.png","body_albedo",False)
 copy_image(SKIN/"normal_xyz.png","body_normal",True)
 copy_image(SKIN/"roughness_r.png","body_roughness",True)
 copy_image(SOURCE/"h0_000_wa_c__basehead_d02.png","face_albedo",False)
 fix_normal(SOURCE/"h0_009_wa_c__young_n01.png","face_normal")
 copy_image(SKIN/"roughness_r.png","face_roughness",True)
 copy_image(HAIR/"hair_albedo.png","hair_albedo",False)
 src_tints={}
 for group,(template,setup,layer,albedo,normal,roughness,resolution,repeats) in GARMENTS.items():
  rgb,name,original_tiling=tint_of(template,setup,layer)
  src_tints[group]={"source_colorScale":name,"original_rgb":rgb,
    "original_matTile":original_tiling,"baked_repeats":repeats,
    "selected_layer":layer}
  bake_tile(SOURCE/(albedo+".png"),group+"_albedo",resolution,repeats,rgb)
  fix_normal(SOURCE/(normal+".png"),group+"_normal")
  if roughness:
   bake_tile(SOURCE/(roughness+".png"),group+"_roughness",
             resolution,repeats)
 mat=xml_materials()
 destination=STAGE/"hd_appearance.ytd"
 args=[str(YTD),"pack"]
 for name,data in sorted(OUTPUTS.items()):
  args+=["--texture",name+"="+str(data["file"])]
 for name,data in sorted(OUTPUTS.items()):
  if data["linear"]:args+=["--linear-entry",name]
 args+=["--output",str(destination)]
 subprocess.run(args,check=True,timeout=180)
 subprocess.run([str(YTD),"validate","--input",str(destination)],
  check=True,timeout=35)
 subprocess.run([str(YMAT),"verify","--input",str(mat)],check=True,timeout=35)
 report={"schema":"northstar.character.hd-material-audit.v1",
  "original_source_albedo":True,
  "skin_and_face_original_normal_z_reconstructed":True,
  "garment_original_global_normals_z_reconstructed":True,
  "garment_base_textures":"RED4 original MLTemplate colorTexture sampled with source tint",
  "full_REDEngine_MLSetup_MLMask_material_parity":False,
  "cloth_uv_tile_count_calibrated":True,
  "hair_material":"original alpha-card map and source black_carbon hair profile",
  "hair_alpha_cutoff":0.20,
  "texture_count":len(OUTPUTS),
  "garment_source_tints":src_tints,
  "entries":{key:{"resolution":struct.unpack_from(">II",
    data["file"].read_bytes(),16),"linear":data["linear"]}
    for key,data in OUTPUTS.items()},
  "gpu_visual_verified":False}
 (STAGE/"hd_material_audit.json").write_text(
  json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
 print(json.dumps({"ok":True,"entries":len(OUTPUTS),
  "ytd_bytes":destination.stat().st_size,
  "ymat_bytes":mat.stat().st_size,
  "tints":src_tints},ensure_ascii=False))

if __name__=="__main__":main()

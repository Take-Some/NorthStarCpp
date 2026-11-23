"""Read-only comparison of source hair against installed native YDD."""
import json,struct,zlib,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa import build_female_urban_hd as hd
from tools.qa.build_native_female_character import read_glb
def sections(path):
 b=path.read_bytes()
 if b[:4]!=b"NEF8":raise ValueError("Not NEF8")
 comp,size=struct.unpack_from("<QQ",b,16)
 raw=zlib.decompress(b[-comp:],-15)
 if len(raw)!=size:raise ValueError("Decompressed size mismatch")
 cursor=struct.unpack_from("<Q",raw,32)[0]+72
 count=struct.unpack_from("<I",raw,56)[0]
 rows={}
 for _ in range(count):
  nameoff,_,nv,ni,*_=struct.unpack_from("<4I6f2I",raw,cursor)
  cursor+=48
  first=120+nameoff
  name=raw[first:raw.index(b"\x00",first)].decode("utf8")
  rows[name]=(raw,cursor,nv,ni)
  cursor+=nv*80+ni*4
 return rows
def compare(entry,mesh):
 raw,cursor,nv,ni=entry
 if (nv,ni)!=(len(mesh.vertices),len(mesh.indices)):
  return {"pass":False,"reason":"count mismatch"}
 ib=cursor+nv*80
 idx=struct.unpack_from("<"+str(ni)+"I",raw,ib)
 if tuple(mesh.indices)!=idx:return {"pass":False,"reason":"index mismatch"}
 badgeo=badskin=0
 for i,(p,n,uv,j,w) in enumerate(mesh.vertices):
  actual=struct.unpack_from("<8f",raw,cursor+i*32)
  expect=hd.mesh_to_authored_coordinates(p)+hd.mesh_to_authored_coordinates(n)+tuple(uv)
  if max(abs(a-b) for a,b in zip(actual,expect))>2e-5:badgeo+=1
  sb=cursor+nv*32+i*48
  bones=struct.unpack_from("<4H",raw,sb)+struct.unpack_from("<4H",raw,sb+24)
  weights=struct.unpack_from("<4f",raw,sb+8)+struct.unpack_from("<4f",raw,sb+32)
  if bones!=tuple(j) or max(abs(a-b) for a,b in zip(weights,w))>2e-5:badskin+=1
 return {"pass":not (badgeo or badskin),"vertices":nv,
         "geometryUVNormalMismatches":badgeo,"skinWeightMismatches":badskin}
def run():
 _,native,world=hd.target_skeleton()
 inv=json.loads((ROOT/"out/qa/cp77_real_variants/source_inventory.json").read_text("utf8"))["source_items"]
 base=hd.SHARED/"characters/humanoid/variants"
 cache={}
 for key,tag,prefix in (("pixie_hair","pixie_hair","hair_pixie"),
                         ("corporate_hair","corporate_hair","hair_corporate"),
                         ("canonical_hair",None,"hair")):
  src=Path(inv[tag]["glb"][0]["path"]) if tag else hd.VAR/"source/hair/modern_bob.glb"
  doc,_=read_glb(src)
  roles=tuple(prefix+("_"+str(i) if tag else "") for i in range(len(doc["meshes"])))
  cache[key]=hd.read_source_glb(src,roles,native,world)
 rows={}
 for file in sorted(base.glob("*/assembly.json")):
  d=json.loads(file.read_text("utf8"))
  key=d.get("sourceParts",{}).get("hair","canonical_hair")
  if key not in cache:continue
  cooked=sections(hd.SHARED/d["runtimeModel"])
  result={}
  for m in cache[key]:
   result[m.name]=compare(cooked[m.name],m) if m.name in cooked else {"pass":False,"reason":"missing section"}
  rows[d["id"]]={"hair":key,"sections":result,"pass":all(x["pass"] for x in result.values())}
 return {"status":"PASS" if rows and all(x["pass"] for x in rows.values()) else "BLOCKED",
         "schema":"northstar.character.native-hair-cooking.v1","characters":rows,
         "gpuVisualVerified":False}
if __name__=="__main__":
 r=run()
 out=ROOT/"out/qa/native_hair_cooking_audit.json"
 out.parent.mkdir(parents=True,exist_ok=True)
 out.write_text(json.dumps(r,indent=2)+"\n","utf8")
 print(json.dumps(r,indent=2))

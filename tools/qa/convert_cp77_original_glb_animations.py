#!/usr/bin/env python3
"""Convert a WolvenKit-exported ORIGINAL RED4 .anims GLB to NorthStar YCD.

Only rig-consistent source clips are admitted. 30-Hz resampling is documented;
no synthetic animation sources, no renamed rig indices, no gameplay claims.
"""
import argparse,bisect,hashlib,json,math,struct,zlib,sys,shutil,os
from pathlib import Path
from blake3 import blake3
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.import_cp77_humanoid_rigs import decode
BASE=ROOT/"out/qa/cp77_npc_source_inventory"
PROJECT=ROOT.parent/"Projects/CyberpunkRendererBenchmark"
def glb(path):
 b=path.read_bytes()
 if len(b)<28 or b[:4]!=b"glTF" or struct.unpack_from("<I",b,8)[0]!=len(b):
  raise ValueError("Invalid glTF 2 binary")
 off=12;j=None;blob=None
 while off<len(b):
  n,kind=struct.unpack_from("<I4s",b,off);off+=8
  part=b[off:off+n];off+=n
  if kind==b"JSON":j=json.loads(part)
  if kind==b"BIN\x00":blob=part
 if not j or blob is None:raise ValueError("GLB JSON/BIN missing")
 return j,blob
def accessor(doc,blob,idx):
 a=doc["accessors"][idx];view=doc["bufferViews"][a["bufferView"]]
 count=int(a["count"]);width={"SCALAR":1,"VEC3":3,"VEC4":4}.get(a["type"])
 if width is None or a.get("componentType")!=5126 or a.get("sparse"):
  raise ValueError("Unsupported animation accessor (expected dense f32)")
 stride=int(view.get("byteStride",width*4))
 if stride<width*4:raise ValueError("Invalid animation stride")
 off=int(view.get("byteOffset",0))+int(a.get("byteOffset",0))
 if off+(count-1)*stride+width*4>len(blob) or count>100000:
  raise ValueError("Animation accessor outside source BIN")
 return [struct.unpack_from("<"+str(width)+"f",blob,off+i*stride) for i in range(count)]
def unit(q):
 n=math.sqrt(sum(v*v for v in q))
 if n<1e-9:raise ValueError("Zero motion quaternion")
 return tuple(v/n for v in q)
def interp(keys,values,t,kind):
 if len(keys)!=len(values) or not keys:raise ValueError("Missing animation key")
 if len(keys)==1 or t<=keys[0]:return values[0]
 if t>=keys[-1]:return values[-1]
 i=max(0,bisect.bisect_right(keys,t)-1)
 if keys[i+1]<=keys[i]:raise ValueError("Duplicate frame time")
 if kind=="STEP":return values[i]
 v=(t-keys[i])/(keys[i+1]-keys[i])
 a=values[i];b=values[i+1]
 if len(a)==4:
  a=unit(a);b=unit(b)
  dot=sum(x*y for x,y in zip(a,b))
  if dot<0:b=tuple(-x for x in b);dot=-dot
  if dot>.9995:return unit(tuple(x*(1-v)+y*v for x,y in zip(a,b)))
  ang=math.acos(min(1.,dot));den=math.sin(ang)
  return unit(tuple((math.sin((1-v)*ang)*x+math.sin(v*ang)*y)/den for x,y in zip(a,b)))
 return tuple(x*(1-v)+y*v for x,y in zip(a,b))
def render(glbpath):
 doc,blob=glb(glbpath)
 if len(doc.get("skins",[]))!=1:raise ValueError("Expected one source rig")
 skin=doc["skins"][0];source=skin.get("extras",{}).get("rigPath","")
 slug=Path(source.replace("\\","/")).stem
 if slug not in ("man_base","man_big","woman_base"):
  raise ValueError("Not a source verified humanoid rig: "+str(source))
 ymt=PROJECT/"assets/characters/cp77/rigs"/(slug+".ymt")
 if not ymt.exists():raise FileNotFoundError(ymt)
 joints=decode(ymt.read_bytes()).findall("./Skeleton/Joint")
 ids=skin["joints"]
 if len(joints)!=71 or len(ids)!=len(joints):raise ValueError("Rig joint count mismatch")
 for i,node_id in enumerate(ids):
  name=doc["nodes"][node_id].get("name")
  if name!=joints[i].get("name"):
   raise ValueError(f"Rig name/index disagreement at {i}: {name!r}")
  if skin["extras"]["boneNames"][i]!=name:
   raise ValueError("WolvenKit rig joint identity mismatch")
 binding=[]
 for joint in joints:
  a=joint.attrib
  binding.append((tuple(float(a["t"+k]) for k in "xyz"),
                  tuple(float(a["q"+k]) for k in "xyzw"),
                  tuple(float(a["s"+k]) for k in "xyz")))
 original=next((BASE/"animation_probe").rglob(glbpath.name.removesuffix(".glb")))
 extracted=json.loads(original.with_suffix(".anims.json").read_text(encoding="utf8"))["Data"]["RootChunk"]
 original_rig=extracted["rig"]["DepotPath"]["$value"]
 if original_rig.casefold()!=source.casefold():raise ValueError("Animation source rig mismatch")
 names={x["Data"]["animation"]["Data"]["name"]["$value"]:
        x["Data"]["animation"]["Data"]["animBuffer"]["Data"]
        for x in extracted["animations"]}
 if len(names)!=len(extracted["animations"]):
  raise ValueError("Duplicate source RED4 clip name")
 outputs=[]
 for animation in doc["animations"]:
  name=animation["name"]
  if name not in names or len(name)>200 or not name.isascii():
   raise ValueError("Unknown or invalid original clip name: "+str(name))
  tracks={}
  end=0.
  for channel in animation["channels"]:
   nid=channel["target"]["node"];channel_type=channel["target"]["path"]
   if nid not in ids or channel_type not in ("translation","rotation","scale"):
    raise ValueError("Non-rig or unsupported animated channel")
   idx=ids.index(nid)
   sampler=animation["samplers"][channel["sampler"]]
   interp_kind=sampler.get("interpolation","LINEAR")
   if interp_kind not in ("LINEAR","STEP"):raise ValueError("Unsupported source curve interpolation")
   times=[x[0] for x in accessor(doc,blob,sampler["input"])]
   values=accessor(doc,blob,sampler["output"])
   if len(times)!=len(values) or any(not math.isfinite(x) for x in times):
    raise ValueError("Malformed original keyframe times")
   if any(b<=a for a,b in zip(times,times[1:])):
    raise ValueError("Non-monotone animation time samples")
   if any(not math.isfinite(v) for row in values for v in row):
    raise ValueError("Nonfinite source animated keys")
   if (idx,channel_type) in tracks:raise ValueError("Repeated node channel")
   tracks[(idx,channel_type)]=(times,values,interp_kind)
   end=max(end,times[-1])
  source_clip=names[name]
  frames=int(source_clip["numFrames"])
  duration=float(source_clip["duration"])
  if not 2<=frames<=12000 or abs((frames-1)/30.-duration)>.018:
   raise ValueError("Original RED4 frame count/duration inconsistent")
  if abs(end-duration)>.05:
   raise ValueError("WolvenKit glTF duration differs from original RED4: "+name)
  buf=bytearray(struct.pack("<71I",*range(71)))
  for frame in range(frames):
   t=min(frame/30.,end)
   for i,(pos,rot,scale) in enumerate(binding):
    vals=[]
    for typ,default in (("translation",pos),("rotation",rot),("scale",scale)):
     tr=tracks.get((i,typ))
     vals.extend(interp(tr[0],tr[1],t,tr[2]) if tr else default)
    if not all(math.isfinite(x) for x in vals):raise ValueError("Invalid resulting pose")
    buf.extend(struct.pack("<10f",*vals))
  string=name.encode("ascii")+b"\x00"
  off=(112+len(string)+15)&~15
  raw=bytearray(off);struct.pack_into("<IIQQQQ",raw,0,3,1,48,112,0,off)
  raw[112:112+len(string)]=string
  struct.pack_into("<II",raw,48+16,71,frames)
  struct.pack_into("<ff",raw,48+24,(frames-1)/30.,30.)
  struct.pack_into("<I",raw,48+32,0)
  struct.pack_into("<QQ",raw,48+40,off,len(buf))
  raw.extend(buf)
  packed=zlib.compressobj(9,wbits=-15);body=packed.compress(bytes(raw))+packed.flush()
  header=bytearray(64)
  struct.pack_into("<4sBBHHHIQQ",header,0,b"NEF8",2,6,11,7,2,1,len(body),len(raw))
  header[32:64]=blake3(raw).digest()
  logical=f"animations/cp77/{slug}/{name}.ycd"
  meta={"schema":"newengine.asset.list_file.header_metadata",
        "logical_path":logical,"content_kind":"ycd_clip_dictionary",
        "source_format":"wolvenkit.exported.original.red4.anims.gltf",
        "entries":[{"name":name,"dependencies":[{"kind":"skeleton",
                    "reference":f"characters/cp77/rigs/{slug}.ymt"}]}]}
  asset=bytes(header)+json.dumps(meta,separators=(",",":")).encode()+body
  if len(zlib.decompress(asset[-len(body):],-15))!=len(raw):raise ValueError("YCD packing invalid")
  outputs.append((slug,name,asset,{"source_anim_binary":str(original),
     "source_anim_sha256":hashlib.sha256(original.read_bytes()).hexdigest(),
     "intermediate_glb":str(glbpath),"source_export_glb_sha256":hashlib.sha256(glbpath.read_bytes()).hexdigest(),
     "native_ymt":f"characters/cp77/rigs/{slug}.ymt",
     "source_keys":sum(len(v[0]) for v in tracks.values()),"joint_count":71,
     "fps":30,"frames":frames,"duration_seconds":duration,
     "intermediate_duration_seconds":end,"source_resampled":True,
     "gpu_playback_verified":False}))
 return outputs
def main():
 ap=argparse.ArgumentParser();ap.add_argument("glb",type=Path);ap.add_argument("--apply",action="store_true")
 ap.add_argument("--replace-verified",action="store_true",help="Refresh ONLY assets identical to prior source-conversion report")
 a=ap.parse_args()
 out=render(a.glb);reports=[]
 report=BASE/(a.glb.stem+".conversion.json")
 existing={r["name"]:r for r in json.loads(report.read_text(encoding="utf8"))} if report.exists() else {}
 for slug,name,data,entry in out:
  dest=PROJECT/"assets/animations/cp77"/slug/(name+".ycd")
  if a.apply:
   dest.parent.mkdir(parents=True,exist_ok=True)
   if dest.exists() and dest.read_bytes()!=data:
    old=existing.get(name)
    if not a.replace_verified or not old or hashlib.sha256(dest.read_bytes()).hexdigest()!=old.get("native_ycd_sha256"):
     raise FileExistsError("Refusing to overwrite unknown modified animation: "+str(dest))
    backup=BASE/"previous_source_animations";backup.mkdir(parents=True,exist_ok=True)
    shutil.copy2(dest,backup/(slug+"_"+dest.name+"_"+old["native_ycd_sha256"][:12]+".bak"))
    temp=dest.with_suffix(".pending")
    temp.write_bytes(data);os.replace(temp,dest)
   elif not dest.exists():dest.write_bytes(data)
  entry.update({"name":name,"asset":str(dest),"native_ycd_sha256":hashlib.sha256(data).hexdigest(),
                "installed":dest.exists() and dest.read_bytes()==data})
  reports.append(entry)
 report.write_text(json.dumps(reports,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
 print(json.dumps([{"name":x["name"],"frames":x["frames"],"installed":x["installed"]} for x in reports],indent=2))
if __name__=="__main__":main()

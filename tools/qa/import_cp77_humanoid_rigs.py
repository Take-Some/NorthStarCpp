#!/usr/bin/env python3
"""Exact RED4 animRig aPoseLS -> NorthStar NEF8/YMT; no GPU parity claim."""
import argparse,hashlib,json,math,struct,zlib
from pathlib import Path
import xml.etree.ElementTree as ET
from blake3 import blake3
ROOT=Path(__file__).resolve().parents[2]
SRC=ROOT/"out/qa/cp77_npc_source_inventory/raw/base/characters/base_entities"
DEST=ROOT.parent/"Projects/CyberpunkRendererBenchmark/assets/characters/cp77/rigs"
REPORT=ROOT/"out/qa/cp77_npc_source_inventory/rig_conversion.json"
RIGS=("man_base","man_big","woman_base")
B=(-math.sqrt(.5),0.,0.,math.sqrt(.5))
def mul(a,b):
 x,y,z,w=a;u,v,t,s=b
 return (w*u+x*s+y*t-z*v,w*v-x*t+y*s+z*u,w*t+x*v-y*u+z*s,w*s-x*u-y*v-z*t)
def trs(source):
 t=source["Translation"];q=source["Rotation"];s=source["Scale"]
 pos=(float(t["X"]),float(t["Z"]),-float(t["Y"]))
 quat=(float(q["i"]),float(q["j"]),float(q["k"]),float(q["r"]))
 m=math.sqrt(sum(x*x for x in quat))
 if not .99<m<1.01:raise ValueError("Invalid original RED4 quaternion")
 quat=mul(mul(B,tuple(v/m for v in quat)),(-B[0],-B[1],-B[2],B[3]))
 scale=(float(s["X"]),float(s["Z"]),float(s["Y"]))
 if any(not math.isfinite(v) for v in pos+quat+scale) or any(abs(v)<1e-5 for v in scale):
  raise ValueError("Invalid joint transform")
 return pos+quat+scale
def decode(data):
 if data[:4]!=b"NEF8" or data[4]!=2 or struct.unpack_from("<H",data,6)[0]!=10:
  raise ValueError("Not a NEF8 YMT")
 clen,size=struct.unpack_from("<QQ",data,16)
 if not 0<clen<=len(data)-64 or not 0<size<8_000_000:raise ValueError("Unsafe YMT length")
 raw=zlib.decompress(data[-clen:],-15)
 if len(raw)!=size or blake3(raw).digest()!=data[32:64]:raise ValueError("Invalid YMT checksum")
 return ET.fromstring(raw)
def convert(path,slug):
 raw=path.read_bytes();src=json.loads(raw)["Data"]["RootChunk"]
 if src.get("$type")!="animRig":raise ValueError("Source is not RED4 animRig")
 names=[v["$value"] for v in src["boneNames"]]
 parents=list(map(int,src["boneParentIndexes"]))
 poses=src["aPoseLS"]
 if len(names)!=len(parents) or len(poses)!=len(names) or len(names)!=71 or len(set(names))!=71:
  raise ValueError("Unexpected RED4 humanoid skeleton")
 xml=ET.Element("Metadata")
 skel=ET.SubElement(xml,"Skeleton",source_format="northstar.pc.joint_hierarchy.v1")
 fields=("tx","ty","tz","qx","qy","qz","qw","sx","sy","sz")
 for i,(name,parent,pose) in enumerate(zip(names,parents,poses)):
  if not name or (parent!=-1 and not 0<=parent<i):raise ValueError("Invalid source bone order")
  attrs={"index":str(i),"tag":str(i),"name":name,"parent_index":str(parent)}
  if parent>=0:attrs["parent"]=names[parent]
  attrs.update({k:format(v,".9f") for k,v in zip(fields,trs(pose))})
  ET.SubElement(skel,"Joint",attrs)
 ET.SubElement(skel,"Anchors",eye_height="0")
 body=ET.tostring(xml,encoding="utf8",xml_declaration=True)
 codec=zlib.compressobj(9,wbits=-15);zipdata=codec.compress(body)+codec.flush()
 h=bytearray(64);struct.pack_into("<4sBBHHHIQQ",h,0,b"NEF8",2,6,10,7,2,1,len(zipdata),len(body))
 h[32:64]=blake3(body).digest()
 logical=f"characters/cp77/rigs/{slug}.ymt"
 meta={"schema":"newengine.asset.list_file.header_metadata","logical_path":logical,
       "content_kind":"ymt_skeleton","authored_by":"NorthStar RED4 rig import",
       "source_format":"cyberpunk2077.animRig.aPoseLS","entries":[]}
 data=bytes(h)+json.dumps(meta,separators=(",",":")).encode()+zipdata
 assert len(decode(data).findall("./Skeleton/Joint"))==71
 return data,{"original_rig":str(path),"original_sha256":hashlib.sha256(raw).hexdigest(),
              "native":logical,"native_sha256":hashlib.sha256(data).hexdigest(),
              "bones":71,"original_names":names,"original_parents":parents,
              "skin_bind_matrices_verified":False,"original_animation_playback_verified":False}
def run(apply):
 results={};created=0
 for slug in RIGS:
  path=SRC/slug/(slug+".rig.json")
  if not path.is_file():raise FileNotFoundError(path)
  data,entry=convert(path,slug);target=DEST/(slug+".ymt")
  if apply:
   target.parent.mkdir(parents=True,exist_ok=True)
   if target.exists() and target.read_bytes()!=data:raise FileExistsError("Refusing overwrite: "+str(target))
   if not target.exists():target.write_bytes(data);created+=1
  entry["installed"]=target.exists() and target.read_bytes()==data
  results[slug]=entry
 report={"schema":"northstar.cp77.source-rig-import.v1","created":created,
         "status":"SOURCE_YMT_IMPORTED" if all(r["installed"] for r in results.values()) else "DRY_RUN",
         "rigs":results,"gpu_skinned_npc_verified":False}
 REPORT.parent.mkdir(parents=True,exist_ok=True)
 REPORT.write_text(json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
 return report
if __name__=="__main__":
 ap=argparse.ArgumentParser();ap.add_argument("--apply",action="store_true");a=ap.parse_args()
 r=run(a.apply);print(r["status"],"new",r["created"],"rigs",len(r["rigs"]))

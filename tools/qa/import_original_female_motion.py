#!/usr/bin/env python3
"""Import verified, unmodified-source RED4 motion into NorthStar female YCD.

No procedural keyframes are generated. Input animation channels come solely
from WolvenKit-exported, user-installed RED4 woman_base .anims resources.
30Hz resampling is explicitly noted, root motion is intentionally excluded
by WolvenKit (Jolt motor controls world translation), and the native YCD
logical clip name is an alias while source rotation/translation data is not
artistically modified.
"""
from __future__ import annotations
import argparse,bisect,hashlib,json,math,os,shutil,struct,sys,xml.etree.ElementTree as ET
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tools.qa.import_cp77_humanoid_rigs import decode
from tools.qa.convert_cp77_original_glb_animations import glb,accessor,interp
from tools.qa.build_native_female_character import pack_listfile

SH=ROOT/"engine/northstarcpp/resources/sharedAssets"
PREFIX="characters/humanoid/variants/female_urban_01"
VAR=SH/PREFIX
RIG=SH/"characters/humanoid/skeletons/female_base.ymt"
SOURCE=ROOT.parent/"TMP/FemaleOriginalMotion"
STAGE=ROOT.parent/"TMP/FemaleOriginalNative"
PROFILE=SH/"characters/female_urban_01/character.xml"
CATALOG=VAR/"animations/animations.xml"

# State -> source file and exact original captured animation name.
# Source existence and rig compatibility are validated before applying.
ORIGINAL={
 "idle":("fa_young_crowd_locomotion","idle_stand"),
 "walk":("fa_young_crowd_locomotion","walk_0"),
 "walk_backward":("wa_gang_unarmed_locomotion_relaxed","walk_180"),
 "run":("wa_gang_unarmed_locomotion_relaxed","sprint_0"),
 "sprint":("wa_gang_unarmed_locomotion_combat","sprint_0"),
 "jump":("wa_gang_unarmed_exploration_relaxed","jump_walk_startup"),
 "fall":("wa_gang_unarmed_exploration_relaxed","jump_walk_loop"),
 "land_soft":("wa_gang_unarmed_exploration_relaxed","jump_walk_recover"),
 "land_medium":("wa_gang_unarmed_exploration_relaxed","jump_sprint_recover"),
 "land_hard":("wa_gang_unarmed_exploration_relaxed","jump_sprint_high_recover")
}
LOOPS={"idle","walk","walk_backward","run","sprint","fall"}

def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def checked_source(name,rig_names,source_root=None,rig_path=None,rig_depot=None):
 source_root=SOURCE if source_root is None else source_root
 rig_path=RIG if rig_path is None else rig_path
 orig=source_root/(name+".anims")
 rawjson=source_root/(name+".anims.json")
 exported=source_root/"raw"/(name+".anims.glb")
 for p in (orig,rawjson,exported):
  if not p.is_file():raise FileNotFoundError(p)
 data=json.loads(rawjson.read_text("utf-8-sig"))["Data"]["RootChunk"]
 expected=rig_depot or "base\\characters\\base_entities\\woman_base\\woman_base.rig"
 if data.get("rig",{}).get("DepotPath",{}).get("$value","").lower()!=expected:
  raise ValueError("RED4 package is not woman_base: "+name)
 names={}
 for item in data["animations"]:
  entry=item["Data"]["animation"]["Data"]
  clip=entry["name"]["$value"]
  if clip in names:raise ValueError("Duplicate original clip "+clip)
  names[clip]=entry["animBuffer"]["Data"]
 doc,blob=glb(exported)
 skins=doc.get("skins",[])
 if len(skins)!=1:raise ValueError("Original source must have a single skin")
 skin=skins[0]
 indices=skin["joints"]
 if len(indices)!=71 or len(rig_names)!=71:
  raise ValueError("Non-71 original female skeletal rig")
 if skin.get("extras",{}).get("rigPath","").lower()!=expected:
  raise ValueError("Exported rig source does not match original archive")
 for i,nid in enumerate(indices):
  n=doc["nodes"][nid]["name"]
  if n!=rig_names[i] or skin["extras"]["boneNames"][i]!=n:
   raise ValueError("Retarget mismatch at joint index "+str(i)+": "+n)
 # A name/index match alone does not prove bind compatibility. Reject
 # reparented bones and different proportions/bases before any YCD cook.
 target=decode(rig_path.read_bytes()).findall("./Skeleton/Joint")
 _,bind=binder(rig_path)
 node_to_joint={nid:i for i,nid in enumerate(indices)}
 parents={}
 for parent,node in enumerate(doc["nodes"]):
  for child in node.get("children",[]):
   if child in parents:raise ValueError("GLB node has multiple parents")
   parents[child]=parent
 for i,nid in enumerate(indices):
  node=doc["nodes"][nid]
  if int(target[i].get("parent_index"))!=node_to_joint.get(parents.get(nid),-1):
   raise ValueError("Source joint hierarchy mismatch: "+rig_names[i])
  if "matrix" in node:raise ValueError("Unsupported matrix bind transform: "+rig_names[i])
  for k,(role,default) in enumerate((("translation",(0,0,0)),("rotation",(0,0,0,1)),("scale",(1,1,1)))):
   values=node.get(role,default)
   expected=bind[i][k]
   if len(values)!=len(expected) or not all(math.isfinite(v) for v in values):
    raise ValueError("Invalid source bind transform: "+rig_names[i])
   error=max(abs(x-y) for x,y in zip(values,expected))
   if role=="rotation":error=min(error,max(abs(x+y) for x,y in zip(values,expected)))
   if error>1e-5:raise ValueError("Source bind "+role+" mismatch: "+rig_names[i])
 clips={v["name"]:v for v in doc["animations"]}
 if set(clips)!=set(names):
  raise ValueError("Animation catalog mismatch between WolvenKit source JSON and exported GLB "+name)
 return dict(doc=doc,blob=blob,archive=orig,intermediate=exported,
             metadata=rawjson,source_names=names,clips=clips,skin=indices)

def binder(rig_path=None):
 joints=decode((RIG if rig_path is None else rig_path).read_bytes()).findall("./Skeleton/Joint")
 if len(joints)!=71:raise ValueError("Target female skeleton is not 71 joints")
 names=[joint.get("name") for joint in joints]
 if len(set(names))!=71:raise ValueError("Invalid source joint names")
 rest=[(
  tuple(float(j.get("t"+k)) for k in "xyz"),
  tuple(float(j.get("q"+k)) for k in "xyzw"),
  tuple(float(j.get("s"+k)) for k in "xyz")
 ) for j in joints]
 return names,rest

def convert(state,name,clip,source,binding,prefix=None,loop=None):
 doc,blob=source["doc"],source["blob"]
 original=source["source_names"][clip]
 anim=source["clips"][clip]
 idmap={nid:i for i,nid in enumerate(source["skin"])}
 tracks={}
 end=0.
 for channel in anim["channels"]:
  nid=channel["target"]["node"]
  kind=channel["target"]["path"]
  if nid not in idmap or kind not in ("translation","rotation","scale"):
   raise ValueError("Unrecognized original skeletal animation channel "+state)
  at=idmap[nid]
  sampler=anim["samplers"][channel["sampler"]]
  method=sampler.get("interpolation","LINEAR")
  if method not in ("LINEAR","STEP"):
   raise ValueError("Unsupported source interpolation "+state)
  timeline=[v[0] for v in accessor(doc,blob,sampler["input"])]
  keys=accessor(doc,blob,sampler["output"])
  if len(timeline)!=len(keys) or not timeline or any(b<=a for a,b in zip(timeline,timeline[1:])):
   raise ValueError("Invalid original keyframe time ordering")
  if any(not math.isfinite(v) for row in keys for v in row):
   raise ValueError("Non-finite original keyframe")
  key=(at,kind)
  if key in tracks:raise ValueError("Duplicate original animated bone channel "+str(key))
  tracks[key]=(timeline,keys,method)
  end=max(end,timeline[-1])
 frames=int(original["numFrames"])
 duration=float(original["duration"])
 if not 2<=frames<=3000 or abs((frames-1)/30-duration)>.018 or abs(end-duration)>.05:
  raise ValueError(f"Original RED4 clip duration differs from GLB {state}: frames={frames} end={end} duration={duration}")
 keysout=bytearray(struct.pack("<71I",*range(71)))
 for frame in range(frames):
  t=min(frame/30.,end)
  for j,(pos,quat,scale) in enumerate(binding):
   values=[]
   for channel,default in (("translation",pos),("rotation",quat),("scale",scale)):
    track=tracks.get((j,channel))
    values.extend(interp(*track[:2],t,track[2]) if track else default)
   if not all(math.isfinite(v) for v in values):
    raise ValueError("Bad original animation output values")
   keysout.extend(struct.pack("<10f",*values))
 name_raw=(state+"\x00").encode("ascii")
 data_start=(112+len(name_raw)+15)&~15
 raw=bytearray(data_start)
 struct.pack_into("<IIQQQQ",raw,0,3,1,48,112,0,data_start)
 raw[112:112+len(name_raw)]=name_raw
 struct.pack_into("<II",raw,64,71,frames)
 struct.pack_into("<ff",raw,72,(frames-1)/30.,30.)
 struct.pack_into("<I",raw,80,int(state in LOOPS if loop is None else loop))
 struct.pack_into("<QQ",raw,88,data_start,len(keysout))
 raw.extend(keysout)
 # Native metadata logical-path/clip identity differs, ORIGINAL source
 # frame poses are resampled from the exported source without modification.
 dest=(PREFIX if prefix is None else prefix)+"/animations/"+state+".ycd"
 packed=pack_listfile(11,bytes(raw),dest,"ycd_clip_dictionary")
 return packed,{"state":state,"native_clip":state,"source_clip":clip,
     "source_package":name+".anims",
     "original_package_sha256":sha(source["archive"]),
     "original_json_sha256":sha(source["metadata"]),
     "exported_glb_sha256":sha(source["intermediate"]),
     "new_ycd_sha256":hashlib.sha256(packed).hexdigest(),
     "original_source_is_source_backed":True,
     "artist_authored_pose_changes":False,
     "resampled_to_30hz":True,
     "source_original_frames":frames,
     "duration_seconds":duration,
     "source_key_count":sum(len(v[0]) for v in tracks.values()),
     "source_animated_joint_count":len(set(v[0] for v in tracks)),
     "world_root_motion_exported":False}

def write_xml():
 root=ET.Element("AnimationLibrary",{"version":"1","character":"female_urban_01"})
 for state in ORIGINAL:
  ET.SubElement(root,"Animation",{"name":state,
   "source":PREFIX+"/animations/"+state+".ycd","clip":state})
 for name,clip in (("walk_talk_back","walk_0__talk__neutral_back__01"),
                   ("walk_talk_right","walk_0__talk__neutral_right__01")):
  ET.SubElement(root,"Animation",{"name":name,
    "source":PREFIX+"/animations/"+name+".ycd","clip":clip})
 if CATALOG.exists():
  existing={e.get("name") for e in root.findall("Animation")}
  for e in ET.parse(CATALOG).getroot().findall("Animation"):
   name=e.get("name","")
   if name.startswith("crowd_") and name not in existing:
    expected=PREFIX+"/animations/"+name+".ycd"
    if e.get("source")!=expected or e.get("clip")!=name or not (SH/expected).is_file():
     raise ValueError("Invalid existing crowd extension: "+name)
    root.append(e); existing.add(name)
 ET.indent(root,space="  ")
 xml=STAGE/"animations.xml"
 xml.write_bytes(ET.tostring(root,encoding="utf8",xml_declaration=True))
 return xml

def atomic(src,dst):
 dst.parent.mkdir(parents=True,exist_ok=True)
 target=dst.with_name(dst.name+".original_tmp")
 shutil.copy2(src,target)
 os.replace(target,dst)

def apply(report):
 backup=STAGE/"backup_procedural_before_original_import"
 backup.mkdir(parents=True,exist_ok=True)
 for f in list((VAR/"animations").glob("*.ycd"))+[CATALOG,VAR/"assembly.json",VAR/"female_urban_01.character.json",PROFILE]:
  if f.is_file():
   dst=backup/f.name
   if not dst.exists():shutil.copy2(f,dst)
 for state in ORIGINAL:
  atomic(STAGE/(state+".ycd"),VAR/"animations"/(state+".ycd"))
 atomic(STAGE/"animations.xml",CATALOG)
 atomic(STAGE/"original_motion_audit.json",VAR/"original_motion_audit.json")
 provenance=VAR/"source/original_motion"
 provenance.mkdir(parents=True,exist_ok=True)
 for name in sorted({src for src,_ in ORIGINAL.values()}):
  for suffix in (".anims",".anims.json"):
   source=SOURCE/(name+suffix)
   # Retain only original binaries and metadata in private local workspace,
   # and do not distribute source game archives in published projects.
   atomic(source,provenance/source.name)
 assembly=VAR/"assembly.json"
 doc=json.loads(assembly.read_text("utf8"))
 doc["availableStates"]=list(ORIGINAL)
 doc["fullAnimationGraphVerified"]=False
 doc["animationProvenance"]="source/original_motion"
 doc["originalClipsInstalled"]=True
 assembly.write_text(json.dumps(doc,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
 descriptor=VAR/"female_urban_01.character.json"
 doc=json.loads(descriptor.read_text("utf8"))
 doc["animations"]=[{"state":s,"source":PREFIX+"/animations/"+s+".ycd","clip":s} for s in ORIGINAL]
 doc["authoring"]["animation_source"]="Original RED4 female woman_base animations; 30Hz export; no synthetic keys"
 doc["authoring"]["full_locomotion_graph_verified"]=False
 descriptor.write_text(json.dumps(doc,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
 print("INSTALLED ORIGINAL WOMAN_BASE ANIMATIONS",len(ORIGINAL))

def main():
 ap=argparse.ArgumentParser()
 ap.add_argument("--apply",action="store_true")
 opts=ap.parse_args()
 STAGE.mkdir(parents=True,exist_ok=True)
 names,rest=binder()
 data={}
 for src in sorted({src for src,_ in ORIGINAL.values()}):
  data[src]=checked_source(src,names)
 report={"schema":"northstar.female-urban-original-motion.v1",
         "skeleton":"characters/humanoid/skeletons/female_base.ymt",
         "source_rig":"base\\characters\\base_entities\\woman_base\\woman_base.rig",
         "all_clips_source_backed":True,
         "synthetic_runtime_clips":False,
         "source_export":"WolvenKit original RED4 .anims -> glTF -> native NEF8/YCD",
         "resample_rate_hz":30,
         "gameplay_root_motion_authority":"Jolt",
         "gpu_visual_accepted":False,
         "clips":[]}
 for state,(src,clip) in ORIGINAL.items():
  buf,provenance=convert(state,src,clip,data[src],rest)
  (STAGE/(state+".ycd")).write_bytes(buf)
  report["clips"].append(provenance)
 write_xml()
 (STAGE/"original_motion_audit.json").write_text(
  json.dumps(report,indent=2,ensure_ascii=False)+"\n",encoding="utf8")
 print(json.dumps({"ok":True,"apply":opts.apply,
      "clips":[{"state":c["state"],"source":c["source_clip"],
               "frames":c["source_original_frames"],"bytes":(STAGE/(c["state"]+".ycd")).stat().st_size} for c in report["clips"]]},ensure_ascii=False))
 if opts.apply:apply(report)
if __name__=="__main__":main()

#!/usr/bin/env python3
"""Retarget ORIGINAL 23-track Gruntling YCDs to 24-track Avalanche socket rig.
Only extra source-authored b_MF_Bomb bind joint is added; 23 source tracks
remain BYTE-FOR-BYTE untouched. This is derivation, not original Avalanche animation.
"""
import hashlib,json,math,struct,sys,zlib
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.dev.convert_native_animation_ycd import verify_ycd
from tools.qa.import_cp77_humanoid_rigs import decode
from tools.import_actionrpg_animations import envelope
P=ROOT.parent/"Projects/ActionRPG_NorthStar"
A=P/"assets"
SOURCE=A/"animations/unreal/Enemy/Enemy_Gruntling_Guardian"
DEST=A/"animations/unreal/retargeted_avalanche"
RIG=A/"characters/unreal/rigs/gruntling_guardian.ymt"
COMPANION=A/"characters/unreal/models/Enemy__Enemy_Gruntling_Guardian__SK_Gruntling_Avalanche.skeleton.ymt"
def take(path):
 data=path.read_bytes()
 if data[:4]!=b"NEF8":raise ValueError("Not YCD")
 size=struct.unpack_from("<Q",data,16)[0]
 return zlib.decompress(data[-size:],-15)
def convert():
 old=decode(RIG.read_bytes()).findall("./Skeleton/Joint")
 new=decode(COMPANION.read_bytes()).findall("./Skeleton/Joint")
 if len(old)!=23 or len(new)!=24 or new[-1].get("name")!="b_MF_Bomb":
  raise ValueError("Unexpected Avalanche +1 rig")
 for a,b in zip(old,new):
  if a.get("name")!=b.get("name") or a.get("parent_index")!=b.get("parent_index"):
   raise ValueError("Shared Gruntling skeleton joint hierarchy changed")
  dt=math.sqrt(sum((float(a.get(k))-float(b.get(k)))**2 for k in ("tx","ty","tz")))
  qa=[float(a.get(k))for k in ("qx","qy","qz","qw")]
  qb=[float(b.get(k))for k in ("qx","qy","qz","qw")]
  if dt>.001 or abs(sum(x*y for x,y in zip(qa,qb)))<.99999:
   raise ValueError("Unverified original UE rest pose: cannot append socket")
 extra=new[-1]
 transform=[float(extra.get(k))for k in
            ("tx","ty","tz","qx","qy","qz","qw","sx","sy","sz")]
 pose=struct.pack("<10f",*transform)
 logical_rig=COMPANION.relative_to(A).as_posix()
 files=sorted(SOURCE.rglob("*.ycd"))
 if len(files)!=14:raise ValueError("Expected exactly 14 original Gruntling source YCDs")
 records=[]
 for file in files:
  raw=take(file)
  n,frames=struct.unpack_from("<II",raw,64)
  if n!=23:raise ValueError("Not a source 23-bone Gruntling animation")
  duration,fps=struct.unpack_from("<ff",raw,72)
  data_start,size=struct.unpack_from("<QQ",raw,88)
  if size!=23*(4+frames*40) or data_start+size!=len(raw):
   raise ValueError("Source YCD trajectory stride invalid")
  source=raw[data_start:]
  if tuple(struct.unpack_from("<23I",source))!=tuple(range(23)):
   raise ValueError("Source YCD joint order changed")
  newbody=bytearray(struct.pack("<24I",*range(24)))
  cursor=23*4
  for frame in range(frames):
   fragment=source[cursor:cursor+23*40]
   if len(fragment)!=23*40:raise ValueError("Truncated original YCD frame")
   newbody.extend(fragment)
   newbody.extend(pose)
   cursor+=23*40
  if cursor!=len(source):raise ValueError("Trailing source keyframes")
  name=file.stem+"_Avalanche"
  name_bytes=name.encode("ascii")+b"\0"
  offset=(112+len(name_bytes)+15)&~15
  target=bytearray(offset)
  struct.pack_into("<IIQQQQ",target,0,3,1,48,112,0,offset)
  target[112:112+len(name_bytes)]=name_bytes
  struct.pack_into("<II",target,64,24,frames)
  struct.pack_into("<ff",target,72,duration,fps)
  struct.pack_into("<I",target,80,0)
  struct.pack_into("<QQ",target,88,offset,len(newbody))
  target.extend(newbody)
  logical="animations/unreal/retargeted_avalanche/"+name+".ycd"
  binary=envelope(11,bytes(target),logical,"ycd_clip_dictionary",logical_rig)
  verify=verify_ycd(binary,name)
  out=A/logical
  out.parent.mkdir(parents=True,exist_ok=True)
  if out.exists() and out.read_bytes()!=binary:raise FileExistsError(str(out))
  out.write_bytes(binary)
  records.append({"original":file.relative_to(A).as_posix(),"derived":logical,
                  "original_tracks_byte_identical":True,"extra_joint_bind_only":True,
                  "frames":frames,"verified_tracks":verify["tracks"]})
 report={"schema":"northstar.actionrpg.avalanche_retarget.v1",
         "original_joint_tracks_preserved":23,"added_original_socket":"b_MF_Bomb",
         "source_original_clips":len(records),"derived_animation_clips":records,
         "source_23_track_bone_motion_unchanged":True,
         "is_original_24_bone_animation":False}
 output=P/"migration"/"avalanche_retarget_report.json"
 output.write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n",encoding="utf8")
 print(json.dumps({"original_clips":len(records),"retargeted_tracks":24,"source_tracks_untouched":23,"report":str(output)},ensure_ascii=False))
if __name__=="__main__":convert()

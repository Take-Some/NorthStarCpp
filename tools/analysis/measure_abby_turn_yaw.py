#!/usr/bin/env python3
"""Read-only measure of keyframed Abby turn-in-place yaw in original NEF8/YCD."""
import json,struct,zlib,math
from pathlib import Path
p=Path(__file__).resolve().parents[2]/"engine/northstarcpp/resources/sharedAssets/characters/abby/animations/mm-explore.ycd"
data=p.read_bytes()
if data[:4]!=b"NEF8":raise SystemExit("Not NEF8")
body_size=struct.unpack_from("<Q",data,16)[0]
metadata=json.loads(data[32:len(data)-body_size])
body=memoryview(zlib.decompress(data[len(data)-body_size:],-15))
version,count=struct.unpack_from("<II",body)
table,strings,payload=struct.unpack_from("<QQQ",body,8)[0],struct.unpack_from("<Q",body,16)[0],struct.unpack_from("<Q",body,32)[0]
assert version in (2,3) and table==48 and count==len(metadata["entries"])
def yaw(q):
 x,y,z,w=q
 return math.degrees(math.atan2(2*(w*y+x*z),1-2*(y*y+z*z)))
def angle_delta(a,b):
 return (b-a+180)%360-180
turns=[]
for i in range(count):
 record=table+i*64
 offset=struct.unpack_from("<I",body,record+8)[0]
 name_end=body[strings+offset:payload].tobytes().index(b"\0")
 name=body[strings+offset:strings+offset+name_end].tobytes().decode("utf-8")
 if "idle-turn-" not in name:continue
 tracks,frames=struct.unpack_from("<II",body,record+16)
 duration,fps=struct.unpack_from("<ff",body,record+24)
 start,size=struct.unpack_from("<QQ",body,record+40)
 assert size==tracks*(4+frames*40)
 joint_ids=struct.unpack_from("<"+"I"*tracks,body,start)
 positions=start+tracks*4
 candidates=[]
 for j,jid in enumerate(joint_ids):
  if jid>12:continue
  aa=struct.unpack_from("<ffff",body,positions+j*40+12)
  bb=struct.unpack_from("<ffff",body,positions+((frames-1)*tracks+j)*40+12)
  dy=angle_delta(yaw(aa),yaw(bb))
  candidates.append((jid,round(dy,2)))
 turns.append({"clip":name,"seconds":round(duration,3),"frames":frames,"yaw_delta_deg":candidates})
print(json.dumps(turns,ensure_ascii=False,indent=2))

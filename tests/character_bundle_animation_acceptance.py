"""Structural acceptance: character-native, authored YCD and prefab binding.

NorthStar's own curves are NOT original Naughty Dog ICE motion. This test
verifies actual non-static pose keys, exact YMT indexes and binary layout.
"""
from pathlib import Path
import json
import math
import struct
import xml.etree.ElementTree as ET
import zlib
from blake3 import blake3
from tools.dev.retarget_nightcity_npc_ycd import skeleton
from tools.dev.author_character_ycd import CLIPS, TRACKS

BASE=Path(__file__).resolve().parents[1]/"engine/northstarcpp/resources/sharedAssets"

def check_ycd(path,slug,role,rig):
    data=path.read_bytes()
    assert data[:4]==b"NEF8" and data[4]==2,(slug,role)
    packed,expanded=struct.unpack_from("<QQ",data,16)
    assert 0<packed<=len(data)-64 and 0<expanded<=64*1024*1024
    raw=zlib.decompress(data[-packed:],-15)
    assert len(raw)==expanded and blake3(raw).digest()==data[32:64]
    meta=json.loads(data[64:-packed].decode("utf8"))
    assert meta["logical_path"]==f"characters/{slug}/animations/{role}.ycd"
    assert meta["source_format"]=="northstar.authored.ik-curves.v3"
    assert meta["arm_solver"]=="world_sagittal_and_adduction_v3"
    assert meta["foot_solver"]=="world_space_two_bone_ik"
    assert meta["source_game_animation"] is False
    assert meta["entries"][0]["dependencies"][0]["reference"]==(
        f"characters/{slug}/models/{slug}.ymt")
    version,count,table,strings,_,payload=struct.unpack_from("<IIQQQQ",raw)
    assert (version,count,table)==(3,1,48)
    assert 112<=strings<payload<len(raw)
    namepos=strings+struct.unpack_from("<I",raw,48+8)[0]
    assert raw[namepos:raw.index(b"\0",namepos,payload)].decode()==role
    tracks,frames=struct.unpack_from("<II",raw,48+16)
    assert (tracks,frames)==(len(TRACKS),CLIPS[role][0])
    duration,rate=struct.unpack_from("<ff",raw,48+24)
    assert abs(rate-30.0)<0.0001
    assert abs(duration-(frames-1)/30)<0.0001
    assert struct.unpack_from("<I",raw,48+32)[0]==int(CLIPS[role][1])
    start,size=struct.unpack_from("<QQ",raw,48+40)
    assert payload<=start and size==tracks*(4+40*frames) and start+size==len(raw)
    ids=struct.unpack_from("<"+str(tracks)+"I",raw,start)
    assert len(set(ids))==tracks and max(ids)<len(rig)
    assert [rig[i][0] for i in ids]==list(TRACKS)
    sample_at=start+tracks*4
    changed=False
    originals=[]
    for f in range(frames):
        for j,bone_id in enumerate(ids):
            values=struct.unpack_from("<10f",raw,sample_at+(f*tracks+j)*40)
            assert all(math.isfinite(v) for v in values)
            assert abs(sum(x*x for x in values[3:7])-1.0)<0.015
            assert min(values[7:])>0
            if f==0: originals.append(values)
            else:
                if any(abs(a-b)>0.0001 for a,b in zip(values,originals[j])):
                    changed=True
            if rig[bone_id][0]=="root":
                assert all(abs(values[k]-rig[bone_id][1][k])<1e-4 for k in range(3))
    assert changed,"YCD must contain actual authored motion, not a static bind pose"
    return frames

def audit(slug):
    folder=BASE/"characters"/slug
    profile=ET.parse(folder/"character.xml").getroot()
    assert profile.get("prefab")==f"prefabs/characters/{slug}.nprefab"
    resources=profile.find("Resources")
    for field in ("model","skeleton","material","textures"):
        assert (BASE/resources.get(field)).is_file(),(slug,field)
    prefab=(BASE/profile.get("prefab"))
    assert prefab.is_file() and '"'+resources.get("model")+'"' in prefab.read_text("utf8")
    rig=skeleton(slug)
    catalog=ET.parse(folder/"animations/animations.xml").getroot()
    clips={item.get("name"):item for item in catalog.findall("Animation")}
    assert set(clips)==set(CLIPS)
    total_frames=0
    for role,item in clips.items():
        assert item.get("source")==role+".ycd" and item.get("clip")==role
        total_frames+=check_ycd(folder/"animations"/(role+".ycd"),slug,role,rig)
    assert not list((folder/"animations").rglob("*.iceanim"))
    assert not list((folder/"animations").rglob("*.stm"))
    assert not list((folder/"animations").glob("*retarget*"))
    descriptor=json.loads((folder/(slug+".character.json")).read_text("utf8"))
    assert set(entry["state"] for entry in descriptor["animations"])==set(CLIPS)
    for entry in descriptor["animations"]:
        assert entry["source"]==f"characters/{slug}/animations/{entry['state']}.ycd"
    print("PASS",slug,len(rig),"YMT joints,",len(CLIPS),
          "native YCD,",total_frames,"frames of real authored keys")

if __name__=="__main__":
    for slug in ("ellie","isaac"):audit(slug)

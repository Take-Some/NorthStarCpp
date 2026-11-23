#!/usr/bin/env python3
"""Author a brand-new V8 weapon range. No source-project files are copied."""
from pathlib import Path
import argparse,json,struct,sys
ROOT=Path(__file__).resolve().parents[2]
DEST=ROOT.parent/"Projects/NorthStarWeaponRange"
sys.path.insert(0,str(ROOT))
from tools.dev.scene_binary import pack_listfile,read_nef8_scene_records,validate_nef8_scene

PICKUPS=[
 {"type":"pistol","name":"spawn","x":0.,"y":.55,"z":-5.5},
 {"type":"rifle","name":"east","x":6.,"y":.55,"z":-6.},
 {"type":"pistol","name":"west","x":-13.,"y":.55,"z":-15.},
 {"type":"rifle","name":"northwest","x":-15.,"y":.55,"z":5.},
 {"type":"pistol","name":"east","x":14.,"y":.55,"z":6.},
 {"type":"rifle","name":"northeast","x":13.,"y":.55,"z":16.},
 {"type":"pistol","name":"northwest","x":-12.,"y":.55,"z":16.},
 {"type":"rifle","name":"tower","x":2.5,"y":.55,"z":21.}
]
def text(s):
 b=s.encode("utf-8")
 return struct.pack("<H",len(b))+b
def vec(x,y,z):return struct.pack("<fff",float(x),float(y),float(z))
def entity(id,name,pos,size,color,mass=0,parent=0,visible=True,collision=True,asset=""):
 x,y,z=pos
 return (2,id,text(name)+vec(x,y,z)+struct.pack("<fIfQQ",size,color,mass,id,parent)+
   text("Default")+text("")+text("")+text(asset)+text("")+
   vec(0,0,0)+vec(1,1,1)+struct.pack("<ffBB",0.,1e6,int(visible),int(collision)))
def component(uid,name,data,version=1):
 return (7,uid,text(name)+struct.pack("<II",version,len(data))+data)

def scene():
 records=[(1,0,text("Weapon Range | Scratch")+
            struct.pack("<fffII",150.,220.,1.,64,64))]
 ids=set()
 def add(id,name,pos,size,color,mass=0,parent=0,visible=True,collision=True,asset=""):
  assert id not in ids and id>0
  ids.add(id)
  records.append(entity(id,name,pos,size,color,mass,parent,visible,collision,asset))
 add(1,"Range Pawn",(0,.7,-9),1.5,0x5DAAC9,2)
 add(2,"PlayerController",(0,.7,-9),.25,0x46B9D8,visible=False,collision=False)
 add(3,"CharacterMotor",(0,.7,-9),.2,0x46B9D8,parent=1,visible=False,collision=False)
 add(4,"Camera",(0,2.35,-9),.15,0x46B9D8,parent=1,visible=False,collision=False)
 add(5,"SkeletalMesh",(0,.7,-9),1.,0x608EAC,parent=1,collision=False,
     asset="characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd")
 add(6,"Arena Floor",(0,-50,0),50.,0x293B4E)
 records.extend([
  component(1,"northstar.gameplay.pawn",struct.pack("<III",1,1,1)),
  component(2,"northstar.gameplay.player_controller",struct.pack("<QI",1,1)),
  component(3,"northstar.gameplay.character_motor",
            struct.pack("<6f",2.95,4.44,5.,18.,.35,1.)),
  component(4,"northstar.gameplay.camera_rig",struct.pack("<4f",1.65,75.,-85.,85.)),
  component(4,"northstar.gameplay.camera_attachment",struct.pack("<Ifff",0,0.,0.,0.)),
  component(1,"northstar.physics.collider",
            b'2 0.65 1.8 0.65 0 0 0 4 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 2 "Custom"',4),
  component(5,"northstar.gameplay.skeletal_mesh",
            b'0 0 0 0 "" "" "prefabs/characters/female_urban_01.nprefab"')
 ])
 next_id=7
 stats={"cover":0,"targets":0,"barriers":0,"pickup_markers":0}
 def deco(kind,name,x,y,z,size,color,mass=0,collision=True):
  nonlocal next_id
  add(next_id,name,(x,y,z),size,color,mass,collision=collision)
  next_id+=1
  stats[kind]+=1
 for i,(x,z) in enumerate(((-9,-4),(9,-4),(-8,5),(8,5),
                            (-19,-13),(19,-13),(-17,14),(17,14),
                            (-4,19),(4,19))):
  deco("cover",f"Cover {i+1:02d}",x,.7,z,1.5,0x54697C)
 for i,(x,z) in enumerate(((-5,9),(0,13),(5,9),(-10,20),
                            (10,20),(-2,24),(2,24),(0,-1))):
  deco("targets",f"Target {i+1:02d}",x,.6,z,1.2,0xD94F65,7)
 for x in range(-24,25,4):
  for z in (-25,25):
   deco("barriers",f"Fence X{x} Z{z}",x,1.3,z,2.25,0x33475B)
 for z in range(-21,22,4):
  for x in (-25,25):
   deco("barriers",f"Fence X{x} Z{z}",x,1.3,z,2.25,0x33475B)
 for p in PICKUPS:
  deco("pickup_markers","Pickup Marker "+p["type"]+" "+p["name"],
       p["x"]+1.3,.07,p["z"],.2,
       0xE5B468 if p["type"]=="pistol" else 0x55C8E3,
       collision=False)
 result=pack_listfile(records,record_versions={2:2})
 assert validate_nef8_scene(result)==len(records)
 assert len({id for kind,id,_ in read_nef8_scene_records(result) if kind==2})==len(ids)
 assert len([1 for kind,_,_ in records if kind==7])==7
 return result,{"scene_entities":len(ids),"components":7,
                "pistol_pickups":4,"rifle_pickups":4,**stats}

def config():
 return """// Fresh project-created V8 script. No copied gameplay source.
import { Player, Keys } from "@northstar/engine";
Player.configure({
 enabled:true,
 character:{
   prefab:"prefabs/characters/female_urban_01.nprefab",
   firstPersonViewmodel:{forward:.54,drop:.24,right:.12,armPitch:0},
   resources:{
     model:"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd",
     skeleton:"characters/abby/models/abby.ymt",
     material:"characters/abby/materials/abby.ymat",
     textures:"characters/abby/textures/abby.ytd",
     animations:[
       {name:"idle",source:"characters/abby/animations/mm-explore.ycd",clip:"abby-mm-explore-idle"},
       {name:"walk",source:"characters/abby/animations/mm-explore.ycd",clip:"abby-mm-explore-walk-loop-fw"},
       {name:"run",source:"characters/abby/animations/mm-explore.ycd",clip:"abby-mm-explore-run-loop-fw"},
       {name:"sprint",source:"characters/abby/animations/mm-explore.ycd",clip:"abby-mm-explore-sprint-loop-fw"},
       {name:"jump",source:"characters/abby/animations/traversal.ycd",clip:"abby-ground-jump-run"},
       {name:"fall",source:"characters/abby/animations/fall-medium.ycd",clip:"abby-fall-medium"}
     ]
   },
   states:{idle:"idle",walking:"walk",running:"run",sprinting:"sprint",
           jumping:"jump",falling:"fall",
           armed_first_person_pistol:"idle",armed_third_person_pistol:"idle"},
   renderedByProject:true
 },
 camera:{initialMode:"first_person",toggleKey:Keys.V,
         minDistance:.5,maxDistance:8,wheelStep:.6,transitionSeconds:.3},
 look:{mouseSensitivity:.0024,adsSensitivityMultiplier:.52,
       maxPitch:1.4,gamepadYawSpeed:2.5,gamepadPitchSpeed:2.1},
 movement:{jumpKey:Keys.Space,walkKey:Keys.Control,walkScale:.5,sprintKey:Keys.Shift},
 interaction:{enabled:true,useKey:Keys.E,range:3.6,radius:.28,impulse:9},
 weapon:{
   enabled:true,displayName:"Pistol",prefab:"prefabs/weapon/pistol.nprefab",
   grip:{
     bone:"WeaponRight",offset:{x:0,y:0,z:0},
     rotation:{x:-107.270,y:50.242,z:124.884},
     firstPersonRotation:{x:0,y:0,z:0},
     aimDownSights:{forward:.52,drop:.115,right:.063,armPitch:0}
   },
   audio:"audio/weapon/pistol/pistol.nac",hudAsset:"ui/weapon_hud.nui",
   magazineSize:12,reserveAmmo:72,roundsPerSecond:5,reloadSeconds:1.8,
   damage:35,minimumDamage:16,damageFalloffStart:25,damageFalloffEnd:95,
   accuracyDegrees:0,aimAccuracyDegrees:0,
   range:110,sweepRadius:.055,aimSweepRadius:.006,
   animations:{dictionary:"animations/weapon/pistol/military-pistol.ycd",
               idle:"idle",fire:"p-fire",reload:"p-reload",empty:"p-semiauto-empty"},
   muzzleLocal:{x:0,y:.0738,z:.238},
   ejectionLocal:{x:.011,y:.085,z:.095},
   casingType:"pistol",shellImpulse:1.,impactImpulse:14,fireGain:.95,
   recoil:{pitchRadians:.0072,yawRadians:0,recoverySeconds:.17,
           amplitude:.004,duration:.07,weaponBackMeters:.03,armImpulse:.68}
 },
 session:{pauseKey:Keys.Escape,exitKey:Keys.F10,
          title:"NorthStar Weapon Range (Scratch) | E pick | 1/2 swap | Fire LMB"}
});
"""

def authored_files():
 binary,stats=scene()
 metadata={
   "schema_version":1,"engine":"NorthStarCpp",
   "name":"NorthStar Weapon Range (Scratch)","game_mode":"explore",
   "category":"Games","template":"sandbox",
   "description":"From-scratch V8 FPS with 4 pistols and 4 rifles for engine scripting QA",
   "tags":["Scratch","V8","FPS","Pistol","Mini-14","Pickup"],
   "startup_scene":"main.nscn","state":"playable-development",
   "asset_root":"assets",
   "scripting":{"runtime":"V8","entry":"scripts/main.js"},
   "providers":{"engine.physics":"jolt","engine.render":"vulkan"},
   "ui":{"default":"ui/weapon_hud.nui","format":"northstar.ui/xml/3"}
 }
 return {
  "main.nscn":binary,
  "northstarcpp.project.json":(json.dumps(metadata,indent=2)+"\n").encode(),
  "assets/scripts/playerConfig.js":config().encode(),
  "assets/scripts/main.js":(ROOT/"tools/templates/northstar_weapon_pickup_range.js").read_bytes(),
  "assets/gameplay/weapon_pickups.json":(json.dumps(PICKUPS,indent=2)+"\n").encode(),
  "assets/gameplay/arena_stats.json":(json.dumps(stats,indent=2)+"\n").encode(),
 }

def main():
 ap=argparse.ArgumentParser()
 ap.add_argument("--verify",action="store_true")
 args=ap.parse_args()
 outputs=authored_files()
 for name,data in outputs.items():
  target=DEST/name
  if args.verify:
   if not target.is_file() or target.read_bytes()!=data:
    raise RuntimeError("Missing or drifted scratch asset: "+name)
  else:
   if target.exists() and target.read_bytes()!=data:
    raise RuntimeError("Refusing to overwrite modified project file: "+name)
   if not target.exists():
    target.parent.mkdir(parents=True,exist_ok=True)
    target.write_bytes(data)
 print("PASS scratch range",DEST,"files",len(outputs),
       "entities",scene()[1]["scene_entities"],
       "pistol=4 rifle=4", "verify",args.verify)

if __name__=="__main__":main()

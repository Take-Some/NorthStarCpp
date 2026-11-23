"""Real Player/Jolt/YMT+YCD runtime socket QA in copied FP scene.
This is NOT a static JSON/config mock; every world point is sampled from the
real native skeletal attachment of the equipped pistol via Scene.attachmentPoint.
"""
from __future__ import annotations
import json,os,shutil,subprocess,sys,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.v8_provider.player_e2e import read_marker
SCRIPT=r'''
const A=NorthStar.modules.engine;
let frames=0;
let samples=[];
const cfg=A.Player.config.weapon;
const vlength=p=>Math.hypot(p.x,p.y,p.z);
const diff=(a,b)=>({x:a.x-b.x,y:a.y-b.y,z:a.z-b.z});
A.Events.on("update",()=>{
  ++frames;
  try {
    if(frames>=12 && frames%4===0){
      const gun=A.Scene.findByName("Pistol");
      const body=A.Scene.findByName("SkeletalMesh");
      if(!gun||!body)throw Error("Missing equipped gun or SkeletalMesh");
      const muzzle=A.Scene.attachmentPoint(gun.index,cfg.muzzleLocal);
      const eject=A.Scene.attachmentPoint(gun.index,cfg.ejectionLocal);
      const end=A.Scene.attachmentPoint(gun.index,{
        x:cfg.muzzleLocal.x,y:cfg.muzzleLocal.y,z:cfg.muzzleLocal.z+.1
      });
      const right=A.Scene.attachmentPoint(gun.index,{
        x:cfg.ejectionLocal.x+.1,y:cfg.ejectionLocal.y,z:cfg.ejectionLocal.z
      });
      if(!muzzle||!eject||!end||!right)
        throw Error("Missing skeletal attachment pose for native pistol");
      const socketDistance=vlength(diff(eject,muzzle));
      const barrelStep=vlength(diff(end,muzzle));
      const ejectionStep=vlength(diff(right,eject));
      if(!(socketDistance>.132&&socketDistance<.16&&
           barrelStep>.094&&barrelStep<.106&&
           ejectionStep>.094&&ejectionStep<.106))
        throw Error("Incorrect real weapon-local socket basis or scale: "+
          JSON.stringify({socketDistance,barrelStep,ejectionStep}));
      const eye=A.Player.eye();
      samples.push({frame:frames,gun:gun.index,body:body.index,
        muzzle,eject,eye,socketDistance,barrelStep,ejectionStep});
    }
    if(frames===44){
      if(samples.length<5)throw Error("Missing enough animation-frame samples");
      engine.save.write("weapon_socket_pose",JSON.stringify({
        pass:true,frames,samples
      }));
      engine.session.quit();
    }
  }catch(error){
    engine.save.write("weapon_socket_pose",JSON.stringify({
      pass:false,frames,error:String(error.stack??error),samples
    }));
    engine.session.quit();
  }
});
'''
def run(player:Path):
    player=player.resolve(strict=True)
    project_source=ROOT.parent/"Projects/NorthStarFirstPersonPlatform"
    with tempfile.TemporaryDirectory(prefix="northstar-fp-sockets-") as tmp:
        work=Path(tmp);game=work/"game"
        shutil.copytree(project_source,game)
        appdata=work/"LocalAppData";appdata.mkdir()
        src=game/"assets/scripts/main.js"
        src.write_text(src.read_text("utf-8")+"\n"+SCRIPT+"\n",encoding="utf-8")
        env=os.environ.copy()
        env["LOCALAPPDATA"]=str(appdata)
        env["NORTHSTARCPP_RENDER_PROVIDER"]=env.get(
            "NORTHSTARCPP_QA_RENDER_PROVIDER","d3d12")
        env["NORTHSTARCPP_PHYSICS_PROVIDER"]="jolt"
        cmd=[str(player),"--fps","--scene",str(game/"main.nscn")]
        try:
            result=subprocess.run(cmd,cwd=player.parent,env=env,
                capture_output=True,text=True,errors="replace",timeout=23)
        except subprocess.TimeoutExpired as e:
            print("PLAYER TIMEOUT",str(e),flush=True)
            print("STDERR_TAIL",str(e.stderr or "")[-4500:],flush=True)
            print("STDOUT_TAIL",str(e.stdout or "")[-900:],flush=True)
            raise
        try:
            data=read_marker(appdata,"weapon_socket_pose")
        except Exception as e:
            print("NO SOCKET MARKER: ",e,flush=True)
            print("PLAYER_STDERR_TAIL",result.stderr[-2500:],flush=True)
            raise
        if not data.get("pass") or result.returncode!=0:
            raise AssertionError(json.dumps({
                "data":data,"exit":result.returncode,
                "stderr":result.stderr[-1800:]},ensure_ascii=False))
        samples=data["samples"]
        print("PASS native animated weapon sockets:",len(samples),
            "frame samples, muzzle and ejection from skinned attachment",
            "rigid delta",round(samples[-1]["socketDistance"],5),
            "Player exit",result.returncode,flush=True)
        return data
if __name__=="__main__":
    run(Path(sys.argv[1]))

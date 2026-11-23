import subprocess,os
from pathlib import Path
r=Path(__file__).resolve().parents[1]
p=r.parent/"Projects/ActionRPG_NorthStar"
env=os.environ.copy()
env["NORTHSTARCPP_RENDER_PROVIDER"]="d3d12"
env["NORTHSTARCPP_PHYSICS_PROVIDER"]="jolt"
with (p/"migration/STAGE2_LIVE_VISUAL_QA.log").open("w",encoding="utf8") as f:
 q=subprocess.Popen([str(r/"out/build/northstarcpp_player.exe"),
 "--explore","--warp","--scene",str(p/"ActionRPG_P_NorthStar.nscn"),
 "--shared-assets",str(r/"engine/northstarcpp/resources/sharedAssets")],
 cwd=r,env=env,stdout=f,stderr=subprocess.STDOUT)
(p/"migration/stage2_visual_qa_pid.txt").write_text(str(q.pid),"utf8")
print("VISUAL_QA_PLAYER_PID",q.pid)

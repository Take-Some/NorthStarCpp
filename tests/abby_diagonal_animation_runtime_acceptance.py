"""Full V8/Vulkan/Jolt diagonal gameplay plus original YCD foot-slip QA.
Captures 45-degree gait samples and authored 45-degree pivots.
No authored scene or file is changed: runs an isolated project copy.
"""
from pathlib import Path
import json,os,sys
import abby_real_motion_foot_slip_acceptance as qa

qa.QA=qa.QA.replace("else if(t<3.5)Player.move(1,0);",
                    "else if(t<3.5)Player.move(.7071068,.7071068);")
qa.QA=qa.QA.replace("else if(t<7.1)Player.move(0,-1);",
                    "else if(t<7.1)Player.move(-.7071068,.7071068);")
qa.QA=qa.QA.replace('if(index===qaTravel.root && ref.includes("turn-"))',
                    'if(index===qaTravel.root && (ref.includes("turn-") || ref.includes("loop-fw-45")))')
os.environ["NORTHSTARCPP_QA_CLIP_DIAG"]="1"
if __name__=="__main__":
    qa.run(Path(sys.argv[1]) if len(sys.argv)>1 else
           qa.ROOT/"out/build/northstarcpp_player.exe")

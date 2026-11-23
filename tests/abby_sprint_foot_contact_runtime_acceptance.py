"""Full native Jolt/Vulkan/V8 stop/turn while sprinting, with YCD foot-lock QA."""
from pathlib import Path
import sys,os
import abby_real_motion_foot_slip_acceptance as qa

qa.QA='Events.on("start",()=>Player.sprint(true));\n'+qa.QA
qa.QA=qa.QA.replace("else if(t<3.5)Player.move(1,0);",
                    "else if(t<2.5)Player.move(1,0);")
qa.QA=qa.QA.replace("else if(t<7.1)Player.move(0,-1);",
                    "else if(t<7.1)Player.move(-1,0);")
qa.QA=qa.QA.replace("  const state=Player.motionState();",
                    "  Player.sprint(true);\n  const state=Player.motionState();")
os.environ["NORTHSTARCPP_QA_MIN_SPEED"]="3.7"
os.environ["NORTHSTARCPP_QA_MAX_TURN_REQUESTS"]="2"
qa.QA=qa.QA.replace("qaTravel.plays.push({time:qaTravel.elapsed,clip:ref});",
                    "qaTravel.plays.push({time:qaTravel.elapsed,clip:ref,rate});")
qa.QA=qa.QA.replace("clip:ref,rate});",
                    "clip:ref,rate,stack:new Error().stack.slice(0,450)});")
assert "Player.sprint(true)" in qa.QA

if __name__=="__main__":
    qa.run(Path(sys.argv[1]) if len(sys.argv)>1 else
        qa.ROOT/"out/build/northstarcpp_player.exe")

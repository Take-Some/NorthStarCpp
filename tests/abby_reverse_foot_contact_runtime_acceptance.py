"""Native Abby reverse (W -> S) foot-plant acceptance.
Reuse full-scene Jolt/Vulkan/V8 sole-slip telemetry with opposite input,
not a synthetic animation-only velocity stream."""
from pathlib import Path
import sys
import abby_real_motion_foot_slip_acceptance as qa

before="else if(t<7.1)Player.move(0,-1);"
after="else if(t<7.1)Player.move(-1,0);"
assert qa.QA.count(before)==1,"Original movement QA scenario changed"
qa.QA=qa.QA.replace(before,after)
# Keep enough reverse travel to validate a nonzero net displacement.
qa.QA=qa.QA.replace("else if(t<3.5)Player.move(1,0);",
                    "else if(t<2.5)Player.move(1,0);")

if __name__=="__main__":
    qa.run(Path(sys.argv[1]) if len(sys.argv)>1 else
        qa.ROOT/"out/build/northstarcpp_player.exe")

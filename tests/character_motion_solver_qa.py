"""Numerical IK/foot-ground/seam QA against actual Ellie and Isaac YMT."""
import math
from tools.dev.character_motion_solver import Rig,pose,length,sub
from tools.dev.author_character_ycd import CLIPS

def test(slug):
 rig=Rig(slug)
 maxerr=0; penetrate=0; maxstep=0; maxseam=0
 for name,(count,loop) in CLIPS.items():
  frames=[]
  for frame in range(count):
   edits=pose(rig,name,frame,count)
   p,q=rig.fk(edits,required=("l_toe","r_toe","l_ankle","r_ankle"))
   coords={side:{part:p[rig.index[side+"_"+part]]
                 for part in ("ankle","toe")} for side in ("l","r")}
   frames.append(coords)
   for side in ("l","r"):
    actual=coords[side]["ankle"]
    rest=rig.rest_pos[rig.index[side+"_ankle"]]
    t=frame/(count-1)
    wave=math.sin(math.tau*t+(0 if side=="l" else math.pi))
    if name.startswith(("walk","run","sprint")):
     running=name.startswith(("run","sprint"))
     stride=.28 if name=="sprint" else .23 if running else .17
     lift=.13 if name=="sprint" else .105 if running else .06
     lateral=-1 if name.endswith("_left") else 1 if name.endswith("_right") else 0
     direction=-1 if "backward" in name else 1
     goal=(rest[0]+lateral*stride*wave,
           rest[1]+lift*max(0.,wave)**2,
           rest[2]+(.045 if lateral else direction*stride)*wave)
    elif name=="jump":
     f=math.sin(math.pi*t)**2
     goal=(rest[0],rest[1]+.16*f,rest[2]+.05*f)
    elif name=="fall":
     f=.5+.04*math.cos(math.tau*t)
     goal=(rest[0],rest[1]+.06*f,rest[2]+.04*f)
    else: goal=rest
    maxerr=max(maxerr,length(sub(actual,goal)))
    if name not in ("fall","jump"):
     toe=coords[side]["toe"]
     rest_toe=rig.rest_pos[rig.index[side+"_toe"]]
     penetrate=max(penetrate,rest_toe[1]-toe[1])
  for i in range(1,count):
   for side in ("l","r"):
    maxstep=max(maxstep,length(sub(frames[i][side]["toe"],
                                    frames[i-1][side]["toe"])))
  if loop:
   maxseam=max(maxseam,max(length(sub(frames[0][side]["toe"],
                                    frames[-1][side]["toe"])) for side in ("l","r")))
  print(slug,name,"toe_minY",
        round(min(frames[i][side]["toe"][1] for i in range(count)
                  for side in ("l","r")),4))
 print("RESULT",slug,"max_IK_error",maxerr,"foot_penetration",penetrate,
       "max_step",maxstep,"seam",maxseam)
 assert maxerr<0.002 and penetrate<0.003 and maxseam<0.001 and maxstep<0.15
if __name__=="__main__":
 for slug in ("ellie","isaac"):test(slug)

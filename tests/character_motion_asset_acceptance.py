"""Check ACTUAL packed YCD poses on native YMT (feet, wrists and loops)."""
import math
from tools.dev.audit_character_motion_qa import qa
from tools.dev.author_character_ycd import CLIPS
from tools.dev.character_motion_solver import Rig,length,sub

def check(slug):
 rig=Rig(slug)
 baseline={side:rig.rest_pos[rig.index[side+"_toe"]][1] for side in ("l","r")}
 low_crouch=None
 for clip,(count,cyclic) in CLIPS.items():
  info,frames=qa(slug,clip)
  assert info["frames"]==count
  assert info["knee_separation_min"]>0.10,(slug,clip,"crossed knees")
  for side in ("l","r"):
   toes=[f[side+"_toe"] for f in frames]
   wrists=[f[side+"_wrist"] for f in frames]
   assert min(x[1] for x in toes)>=baseline[side]-0.003,(slug,clip,"foot penetrates floor")
   assert max(length(sub(a,b)) for a,b in zip(toes,toes[1:]))<0.15,(slug,clip,"foot teleport")
   if cyclic:assert length(sub(toes[0],toes[-1]))<0.001,(slug,clip,"loop seam")
   if clip.startswith("land_") or clip=="crouch_idle":
    assert max(abs(x[1]-baseline[side]) for x in toes)<0.003,(slug,clip,"unplanted foot")
   assert all(math.isfinite(v) for point in wrists for v in point)
  # Regression for the old zombie gait: wrists must stay close to the
  # outer hips, not spread horizontally from the shoulders.
  if clip in ("idle","walk","run","sprint"):
   for side in ("l","r"):
    rest=abs(rig.rest_pos[rig.index[side+"_wrist"]][0])
    lateral=max(abs(f[side+"_wrist"][0]) for f in frames)
    assert lateral<rest*0.92,(slug,clip,"zombie-like spread arms",lateral)
  if clip in ("walk","run","sprint"):
   # Natural opposite-arm gait rather than synchronized swinging.
   first=frames[len(frames)//4]
   later=frames[3*len(frames)//4]
   left=first["l_wrist"][2]-later["l_wrist"][2]
   right=first["r_wrist"][2]-later["r_wrist"][2]
   assert left*right<-.008,(slug,clip,"unnatural arm swing phase",left,right)
   assert all(abs(first[side+"_wrist"][1]-
                  rig.rest_pos[rig.index[side+"_shoulder"]][1])>.2
              for side in ("l","r")),(slug,clip,"raised zombie arms")
  if clip=="crouch_idle":low_crouch=info["pelvis_Y_minmax"][1]
  if clip in ("walk","run","sprint"):
   ceiling={"walk":0.085,"run":0.13,"sprint":0.155}[clip]
   toe_lift=max(f["l_toe"][1] for f in frames)-baseline["l"]
   assert 0.01<toe_lift<ceiling,(slug,clip,"unnatural foot lift",toe_lift)
  assert min(length(sub(f["l_wrist"],f["r_wrist"])) for f in frames)>0.45,(slug,clip,"crossed wrists")
 idle,_=qa(slug,"idle")
 assert idle["pelvis_Y_minmax"][0]-low_crouch>0.15,(slug,"no crouch")
 print("PASS",slug,len(CLIPS),"packed YCD: planted feet, natural step heights, un-crossed limbs, clean loops")
if __name__=="__main__":
 for slug in ("ellie","isaac"):check(slug)

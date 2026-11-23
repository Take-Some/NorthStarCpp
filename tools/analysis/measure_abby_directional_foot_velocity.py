"""Audit imported YCD in-place 45/90-degree gait trajectories.

Print robust ground-height-window foot velocities in clip-local XZ.
No root-motion or runtime-controller velocity is assumed.
"""
import math,statistics,sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from tools.analysis.calibrate_endorphin_foot_contacts import (
    load_skeleton,load_clips,ankle_positions)
skeleton=load_skeleton()
clips=load_clips()
turn={"turnBegin":0,"turnEnd":1,"turnDegrees":0}
for gait in ("walk","run"):
 for suffix in ("fw","fw-45l","fw-45r","fw-90l","fw-90r"):
  name=f"abby-mm-explore-{gait}-loop-{suffix}"
  if name not in clips:continue
  c=clips[name]
  speeds=[]
  for side in ("l","r"):
   for bone in ("heel","toe"):
    p=ankle_positions(skeleton,c,f"{side}_{bone}",turn)
    floor=min(q[1] for q in p)
    for i in range(1,len(p)):
     if p[i][1]<floor+.065 and p[i-1][1]<floor+.065:
      speeds.append((-(p[i][0]-p[i-1][0])*c[2],
                     -(p[i][2]-p[i-1][2])*c[2]))
  if not speeds: print(name,"no_ground_windows");continue
  x=statistics.median(v[0] for v in speeds)
  z=statistics.median(v[1] for v in speeds)
  print(name,"ground",len(speeds),"v_x",round(x,3),"v_z",round(z,3),
    "dir_deg",round(math.degrees(math.atan2(x,z)),1),
    "mag",round(math.hypot(x,z),3))

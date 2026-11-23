"""Verify that imported Abby 45/90-degree YCD clips face the actual
NorthStar travel direction; names alone are not trusted for L/R mapping.

The inferred velocity is measured from in-place planted-foot displacement,
not assumed from a GTA/TLOU naming convention.
"""
from pathlib import Path
import math,statistics,sys
import xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools.analysis.calibrate_endorphin_foot_contacts import (
    load_skeleton,load_clips,ankle_positions)
J=load_skeleton()
C=load_clips()
M=ET.parse(ROOT/"engine/northstarcpp/resources/sharedAssets/characters/abby/animations/animations.xml").getroot()
roles={c.get("name"):c.get("clip") for c in M.findall("Animation")}
turn={"turnBegin":0,"turnEnd":1,"turnDegrees":0}
for gait in ("walk","run"):
 for mode in ("diagonal_left","diagonal_right","strafe_left","strafe_right"):
  role=gait+"_"+mode
  name=roles[role]
  clip=C[name]
  samples=[]
  for foot in ("l","r"):
   for joint in ("heel","toe"):
    poses=ankle_positions(J,clip,foot+"_"+joint,turn)
    floor=min(p[1] for p in poses)
    for i in range(1,len(poses)):
     if max(poses[i][1],poses[i-1][1])<floor+.065:
      samples.append((-(poses[i][0]-poses[i-1][0])*clip[2],
                      -(poses[i][2]-poses[i-1][2])*clip[2]))
  assert len(samples)>25,(role,len(samples))
  vx=statistics.median(x for x,z in samples)
  vz=statistics.median(z for x,z in samples)
  expected=-1 if mode.endswith("left") else 1
  assert expected*vx>.65,(role,name,vx,vz)
  angle=math.degrees(math.atan2(abs(vx),abs(vz)))
  if "diagonal" in mode:
   assert 34<angle<57 and vz>.6,(role,name,angle,vz)
  else:
   assert angle>74,(role,name,angle)
  print(role,name,"measured_deg",round(math.degrees(math.atan2(vx,vz)),1))
print("PASS 8 directional roles grounded in measured YCD foot travel")

"""Compare keyed heel/toe stance trajectories against locomotion speed.
Offline geometry analysis only; Jolt probes remain authoritative."""
import math,statistics,sys,argparse,xml.etree.ElementTree as ET
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from tools.analysis.calibrate_endorphin_foot_contacts import load_clips,load_skeleton,ankle_positions,contact_events
J=load_skeleton();C=load_clips()
roles=[("walk","abby-mm-explore-walk-loop-fw",1.48),
 ("run","abby-mm-explore-run-loop-fw",2.95),
 ("sprint","abby-mm-explore-sprint-loop-fw",4.44),
 ("walk_diagonal_left","abby-mm-explore-walk-loop-fw-45r",1.48),
 ("walk_diagonal_right","abby-mm-explore-walk-loop-fw-45l",1.48),
 ("run_diagonal_left","abby-mm-explore-run-loop-fw-45r",2.95),
 ("run_diagonal_right","abby-mm-explore-run-loop-fw-45l",2.95),
 ("walk_strafe_left","abby-mm-explore-walk-loop-fw-90r",1.48),
 ("walk_strafe_right","abby-mm-explore-walk-loop-fw-90l",1.48),
 ("run_strafe_left","abby-mm-explore-run-loop-fw-90r",2.51),
 ("run_strafe_right","abby-mm-explore-run-loop-fw-90l",2.86),
 ("walk_backward","abby-mm-explore-walk-loop-bkwd-180",-1.48),
 ("run_backward","abby-mm-explore-run-loop-bkwd-180",-2.95)]
turn={"turnBegin":0,"turnEnd":1,"turnDegrees":0}
EVENTS={}
for role,name,v in roles:
 clip=C[name]
 print("CLIP",role,"frames",clip[1],"fps",clip[2])
 for side in ("left","right"):
  prefix=side[0]
  heel=ankle_positions(J,clip,prefix+"_heel",turn)
  toe=ankle_positions(J,clip,prefix+"_toe",turn)
  diagonal="_diagonal_" in role
  lateral="_strafe_" in role
  sign=-1 if role.endswith("_left") else 1
  vx=sign*(v/math.sqrt(2) if diagonal else v if lateral else 0)
  vz=v/math.sqrt(2) if diagonal else 0 if lateral else v
  def motor(pts):
   return [(p[0]+vx*i/clip[2],p[1],p[2]+vz*i/clip[2])
           for i,p in enumerate(pts)]
  h=motor(heel);t=motor(toe)
  eh=contact_events(h,side,clip[2],tip_positions=t)
  # A source clip without repeatable planted-foot windows must not
  # receive fabricated stance markers; retain physics probes instead.
  if role not in ("run_backward","run_strafe_left"):
   EVENTS.setdefault(name,[]).extend(eh)
  h_low=min(p[1] for p in h);t_low=min(p[1] for p in t)
  low_heel=[i for i,p in enumerate(h) if p[1]<h_low+.07]
  low_toe=[i for i,p in enumerate(t) if p[1]<t_low+.07]
  vh=[math.hypot(h[i][0]-h[i-1][0],h[i][2]-h[i-1][2])*clip[2] for i in range(1,len(h))]
  vt=[math.hypot(t[i][0]-t[i-1][0],t[i][2]-t[i-1][2])*clip[2] for i in range(1,len(t))]
  ground_v=[min(vh[i-1],vt[i-1]) for i in range(1,len(h)) if i in low_heel or i in low_toe]
  print(side,"events",eh,"near_floor_frames",len(set(low_heel)|set(low_toe)),
   "median_near_floor_speed",round(statistics.median(ground_v),3) if ground_v else None)

parser=argparse.ArgumentParser()
parser.add_argument("--output",type=Path)
args=parser.parse_args()
if args.output:
 source=Path(__file__).resolve().parents[2]/"engine/northstarcpp/resources/sharedAssets/characters/abby/animations/mm-explore.ycd.contacts.xml"
 xml=ET.parse(source)
 root=xml.getroot()
 existing={element.get("name") for element in root.findall("Clip")}
 for name,markers in EVENTS.items():
  if name in existing:
   print("EXISTING",name,"preserved")
   continue
  clip=ET.SubElement(root,"Clip",name=name)
  for frame,chain,phase in sorted(markers,key=lambda item:item[0]):
   ET.SubElement(clip,"Event",frame=str(frame),chain=chain,phase=phase)
 ET.indent(xml,space="  ")
 args.output.parent.mkdir(parents=True,exist_ok=True)
 xml.write(args.output,encoding="utf-8",xml_declaration=True)
 print("CANDIDATE",args.output,"clips",len(EVENTS))


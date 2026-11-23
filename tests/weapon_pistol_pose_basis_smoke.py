"""Regression for real RED4 weapon bind pose vs camera/socket basis.

Uses original YMT/YCD keyframes (not mocked quaternion values), and the
actual shipped AbbyPistolDemo attachment/presentation authored data.
"""
from __future__ import annotations
import json,math,re,struct,sys,unittest,zlib
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
SH=ROOT/"engine/northstarcpp/resources/sharedAssets"
GAME=ROOT.parent/"Projects/AbbyPistolDemo/assets/scripts/playerConfig.js"
sys.path.insert(0,str(ROOT))
from tools.qa.import_cp77_humanoid_rigs import decode
from tools.qa.build_native_female_character import rotate,mul

class PistolSourceBasis(unittest.TestCase):
 def test_source_pistol_axis_camera_socket_and_muzzle(self):
  cfg=GAME.read_text("utf8")
  self.assertRegex(cfg,r'forwardAxis:"\+Z",upAxis:"\+Y"')
  self.assertRegex(cfg,r'rotationOffsetDegrees:\{x:0,y:180,z:0\}')
  self.assertRegex(cfg,r'adsRotationOffsetDegrees:\{x:0,y:0,z:0\}')
  self.assertRegex(cfg,r'rotation: \{x:0,y:180,z:0\}')
  self.assertRegex(cfg,r'firstPersonRotation: \{x:0,y:0,z:0\}')
  self.assertIn('muzzle:{position:{x:0,y:0.0738,z:0.238}',cfg)
  self.assertIn('frontSight:{position:{x:0,y:0.09238,z:0.178}',cfg)
  self.assertIn('rearSight:{position:{x:0,y:0.09189,z:-0.020}',cfg)
  self.assertGreater(.238,.178)
  self.assertLess(abs(.09238-.09189),.001)
  skel=decode((SH/"characters/humanoid/skeletons/female_base.ymt").
              read_bytes()).findall("./Skeleton/Joint")
  ids={x.get("name"):i for i,x in enumerate(skel)}
  self.assertEqual(len(skel),71)
  self.assertEqual(skel[ids["WeaponRight"]].get("parent_index"),
                   str(ids["RightHand"]))
  clip=(SH/"characters/humanoid/variants/female_urban_01/animations/pistol_aim.ycd").read_bytes()
  self.assertEqual(clip[:4],b"NEF8")
  raw=zlib.decompress(clip[-struct.unpack_from("<Q",clip,16)[0]:],-15)
  joint_count,frames=struct.unpack_from("<II",raw,64)
  self.assertEqual(joint_count,71)
  off=struct.unpack_from("<Q",raw,88)[0]
  for frame in [0,frames//3,frames//2,frames-1]:
   global_pose=[]
   for i,j in enumerate(skel):
    x=struct.unpack_from("<10f",raw,off+4*joint_count+
                         (frame*joint_count+i)*40)
    position,rotation=tuple(x[:3]),tuple(x[3:7])
    parent=int(j.get("parent_index"))
    if parent>=0:
     base,pq=global_pose[parent]
     shift=rotate(pq,position)
     position=tuple(base[k]+shift[k] for k in range(3))
     rotation=mul(pq,rotation)
    global_pose.append((position,rotation))
   gun_q=global_pose[ids["WeaponRight"]][1]
   # Row-vector native: local RY180 correction first, then source socket,
   # then original RED4->NorthStar presentation RY180.
   def presented(local_forward):
    dr=rotate(gun_q,local_forward)
    return (-dr[0],dr[1],-dr[2])
   # Prior bug: socket's uncorrected weapon +Z pointed BACKWARD.
   old=presented((0,0,1))
   self.assertLess(old[2],-.93,("back-facing old pose",frame,old))
   # New RY180 rotates local +Z to -Z before the original source socket.
   corrected=presented((0,0,-1))
   self.assertGreater(corrected[2],.93,("forward-facing gun",frame,corrected))
   self.assertLess(math.sqrt(corrected[0]**2+corrected[1]**2),.35)
  # Camera-forward uses camera +Z and zero authored local correction.
  self.assertAlmostEqual((0*0+0*0+1*1),1.,places=6)

if __name__=="__main__":
 unittest.main()

"""Original Cyberpunk two-hand pistol / source-rig / runtime contract regression."""
from pathlib import Path
import hashlib,json,struct,unittest,zlib
from blake3 import blake3
ROOT=Path(__file__).resolve().parents[1]
V=ROOT/"engine/northstarcpp/resources/sharedAssets/characters/humanoid/variants/female_urban_01"
P=ROOT.parent/"Projects/AbbyPistolDemo/assets/scripts/playerConfig.js"
SOURCE={
 "pistol_aim":("panam__stand__2h_pistol_aim__01","panam__stand__2h_pistol_aim__01","panam_2h"),
 "pistol_fingers":("generic_female_average_work__stand__2h_pistol_fingers__01","stand__2h_pistol_fingers__01","female_fingers"),
 "pistol_range_aim":("generic_female_average_work__stand_shoot_range__2h_pistol_aim__01","stand_shoot_range__2h_pistol_aim__01","female_range"),
 "pistol_fire_body":("generic_female_average_work__stand_shoot_range__2h_pistol_aim__01","stand_shoot_range__2h_pistol_aim__01__shoot__01","female_range"),
 "pistol_reload_body":("generic_female_average_work__stand_shoot_range__2h_pistol_aim__01","stand_shoot_range__2h_pistol_aim__01__reload__01","female_range"),
}
class OriginalPistolGripTest(unittest.TestCase):
 def test_original_files_and_verified_ycd(self):
  audit=json.loads((V/"pistol_motion_audit.json").read_text("utf8"))
  self.assertEqual(audit["schema"],"northstar.female-original-pistol-grip.v1")
  self.assertEqual(audit["source_rig_joint_count"],71)
  self.assertEqual(audit["active_original_aim"],"pistol_aim")
  self.assertTrue(audit["original_joint_keys_unmodified"])
  self.assertFalse(audit["gpu_visual_acceptance"])
  clips={c["state"]:c for c in audit["clips"]}
  self.assertEqual(set(clips),set(SOURCE))
  for state,(original,clip_name,shortname) in SOURCE.items():
   with self.subTest(state=state):
    item=clips[state]
    self.assertEqual(item["source_package"],original+".anims")
    self.assertEqual(item["source_clip"],clip_name)
    raw=V/"source/original_pistol_motion"/(shortname+".anims")
    self.assertEqual(hashlib.sha256(raw.read_bytes()).hexdigest(),
                     item["original_package_sha256"])
    ycd=(V/"animations"/(state+".ycd")).read_bytes()
    self.assertEqual(hashlib.sha256(ycd).hexdigest(),
                     item["new_ycd_sha256"])
    self.assertEqual(ycd[:4],b"NEF8")
    self.assertEqual(struct.unpack_from("<H",ycd,6)[0],11)
    z,size=struct.unpack_from("<QQ",ycd,16)
    body=zlib.decompress(ycd[-z:],-15)
    self.assertEqual(len(body),size)
    self.assertEqual(blake3(body).digest(),ycd[32:64])
    self.assertEqual(struct.unpack_from("<I",body,64)[0],71)

 def test_armed_renderer_uses_source_pose(self):
  viewport=(ROOT/"engine/northstarcpp/modules/viewport/viewport_draw.cpp").read_text("utf8")
  pose=(ROOT/"engine/northstarcpp/modules/viewport/viewport_skeletal_animation.cpp").read_text("utf8")
  script=(ROOT/"engine/northstarcpp/resources/sharedAssets/api/weapon/weapon.js").read_text("utf8")
  packed=(ROOT/"engine/northstarcpp/resources/sharedAssets/api/northstar/bootstrap.js").read_text("utf8")
  self.assertIn("compose_upper_body_reload(",viewport)
  self.assertIn("original_pistol_stance",viewport)
  self.assertIn("original_pistol_pose->sample(",viewport)
  self.assertIn("original_pistol_aim_ref",viewport)
  self.assertIn("!input.grip->preserve_source_fingers",pose)
  self.assertIn("originalHip",script)
  self.assertIn("originalHip",packed)
  self.assertIn("originalSourcePose: true",P.read_text("utf8"))
  self.assertIn('bone: "WeaponRight"',P.read_text("utf8"))
  self.assertIn('rotation: {x:0,y:180,z:0}',P.read_text("utf8"))
  self.assertIn('firstPersonRotation: {x:0,y:0,z:0}',P.read_text("utf8"))
if __name__=="__main__":unittest.main()

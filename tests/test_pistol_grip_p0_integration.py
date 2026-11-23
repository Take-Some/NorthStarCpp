"""P0 integration checks; run independently of GUI/GPU acceptance."""
import pathlib,re,unittest,xml.etree.ElementTree as ET
R=pathlib.Path(__file__).resolve().parents[1]
E=R/"engine/northstarcpp"
A=E/"resources/sharedAssets/characters/humanoid/variants/female_urban_01/animations"
P=R.parent/"Projects/AbbyPistolDemo/assets/scripts/playerConfig.js"
class PistolP0(unittest.TestCase):
 def test_reload_character_routing(self):
  src=(E/"modules/viewport/viewport_draw.cpp").read_text("utf8")
  for v in ("const bool character_reload=","view->weapon_reload",
            "body_reload=original_reload || character_reload",
            "if(character_reload && selected_clip)","original_pistol_reload_pose->sample",
            "compose_upper_body_reload","original_pistol_reload_seconds"):
   self.assertIn(v,src,v)
 def test_reload_duration_parity(self):
  self.assertTrue((A/"pistol_reload_body.ycd").is_file())
  profile=ET.parse(A/"weapon_grips.xml").getroot().find("Profile")
  duration=float(profile.attrib["reload_seconds"])
  config=P.read_text("utf8")
  self.assertAlmostEqual(duration,float(re.search(r"reloadSeconds:\s*([0-9.]+)",config).group(1)))
  self.assertIn("<xmlattr>.reload_seconds",(E/"modules/viewport/viewport_weapon_grip_profiles.cpp").read_text("utf8"))
 def test_hip_arms_render(self):
  self.assertIn("firstPersonViewmodel: {forward:0.52,drop:0.17,right:0.12,armPitch:0}",P.read_text("utf8"))
  self.assertIn("skeletal_frame.wants_hand_grip(object.node.id)",(E/"modules/viewport/viewport_draw.cpp").read_text("utf8"))
  self.assertIn("first_person_arm_visibility",(E/"modules/viewport/viewport_arm_visibility.hpp").read_text("utf8"))
 def test_original_fingers(self):
  self.assertTrue((A/"pistol_fingers.ycd").is_file())
  src=(E/"modules/viewport/viewport_skeletal_animation.cpp").read_text("utf8")
  self.assertIn("preserve_source_fingers",src)
  self.assertIn("apply_finger_bends",src)
if __name__=="__main__":unittest.main()

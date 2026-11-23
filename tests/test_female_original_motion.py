"""Regression for source-backed original female motion and corrected bind space."""
from pathlib import Path
import hashlib,json,struct,unittest,zlib,xml.etree.ElementTree as ET
from blake3 import blake3

ROOT=Path(__file__).resolve().parents[1]
SH=ROOT/"engine/northstarcpp/resources/sharedAssets"
V=SH/"characters/humanoid/variants/female_urban_01"
CLIPS=("idle","walk","walk_backward","run","sprint",
       "jump","fall","land_soft","land_medium","land_hard")
SOURCE={
 "idle":("fa_young_crowd_locomotion","idle_stand"),
 "walk":("fa_young_crowd_locomotion","walk_0"),
 "walk_backward":("wa_gang_unarmed_locomotion_relaxed","walk_180"),
 "run":("wa_gang_unarmed_locomotion_relaxed","sprint_0"),
 "sprint":("wa_gang_unarmed_locomotion_combat","sprint_0"),
 "jump":("wa_gang_unarmed_exploration_relaxed","jump_walk_startup"),
 "fall":("wa_gang_unarmed_exploration_relaxed","jump_walk_loop"),
 "land_soft":("wa_gang_unarmed_exploration_relaxed","jump_walk_recover"),
 "land_medium":("wa_gang_unarmed_exploration_relaxed","jump_sprint_recover"),
 "land_hard":("wa_gang_unarmed_exploration_relaxed","jump_sprint_high_recover")
}
class OriginalFemaleMotionTest(unittest.TestCase):
 def test_all_runtime_clips_are_original_red4_motion(self):
  audit=json.loads((V/"original_motion_audit.json").read_text("utf8"))
  self.assertEqual(audit["schema"],"northstar.female-urban-original-motion.v1")
  self.assertTrue(audit["all_clips_source_backed"])
  self.assertFalse(audit["synthetic_runtime_clips"])
  self.assertEqual(audit["source_rig"],"base\\characters\\base_entities\\woman_base\\woman_base.rig")
  results={entry["state"]:entry for entry in audit["clips"]}
  self.assertEqual(set(results),set(CLIPS))
  for name,(package,source_clip) in SOURCE.items():
   with self.subTest(state=name):
    entry=results[name]
    self.assertEqual(entry["source_package"],package+".anims")
    self.assertEqual(entry["source_clip"],source_clip)
    self.assertTrue(entry["original_source_is_source_backed"])
    self.assertFalse(entry["artist_authored_pose_changes"])
    self.assertTrue(entry["resampled_to_30hz"])
    binary=V/"source/original_motion"/entry["source_package"]
    self.assertEqual(hashlib.sha256(binary.read_bytes()).hexdigest(),
                     entry["original_package_sha256"])
    ycd=V/"animations"/(name+".ycd")
    content=ycd.read_bytes()
    self.assertEqual(hashlib.sha256(content).hexdigest(),entry["new_ycd_sha256"])
    self.assertEqual(content[:4],b"NEF8")
    self.assertEqual(struct.unpack_from("<H",content,6)[0],11)
    compressed,raw_size=struct.unpack_from("<QQ",content,16)
    raw=zlib.decompress(content[-compressed:],-15)
    self.assertEqual(len(raw),raw_size)
    self.assertEqual(blake3(raw).digest(),content[32:64])
    bones,frames=struct.unpack_from("<II",raw,64)
    self.assertEqual(bones,71)
    self.assertEqual(frames,entry["source_original_frames"])
    self.assertEqual(struct.unpack_from("<71I",raw,
      struct.unpack_from("<Q",raw,88)[0]),tuple(range(71)))

 def test_original_clips_are_live_and_hd_mesh_bind_basis_is_correct(self):
  catalog=ET.parse(V/"animations/animations.xml").getroot()
  active={c.get("name"):c for c in catalog.findall("Animation")}
  for state in CLIPS:
   self.assertIn(state,active)
   self.assertEqual(active[state].get("clip"),state)
  assembly=json.loads((V/"assembly.json").read_text("utf8"))
  self.assertEqual(set(assembly["availableStates"]),set(CLIPS))
  report=json.loads((V/"hd_import_audit.json").read_text("utf8"))
  self.assertTrue(report["mesh_to_skeleton_bind_corrected"])
  self.assertIn("inverse RY180",report["vertex_and_normal_space"])
  self.assertEqual(report["vertex_count"],45831)
  model=(V/"models/female_urban_01.ydd").read_bytes()
  comp=struct.unpack_from("<Q",model,16)[0]
  raw=zlib.decompress(model[-comp:],-15)
  offset=struct.unpack_from("<Q",raw,32)[0]
  matrix=struct.unpack_from("<16f",raw,offset+8)
  self.assertAlmostEqual(matrix[0],-1.,places=4)
  self.assertAlmostEqual(matrix[5], 1.,places=4)
  self.assertAlmostEqual(matrix[10],-1.,places=4)
  config=ET.parse(SH/"characters/female_urban_01/character.xml").getroot()
  states=config.find("States")
  for role,clip in [("idle","idle"),("walking","walk"),("running","run"),
                    ("sprinting","sprint"),("jumping","jump"),("falling","fall")]:
   self.assertEqual(states.get(role),clip)

if __name__=="__main__":unittest.main()

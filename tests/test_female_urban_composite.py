"""Structural production gate for original-source volumetric female NPC."""
from pathlib import Path
import json
import struct
import unittest
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[1]
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
PREFIX="characters/humanoid/variants/female_urban_01/"
VAR=SHARED/PREFIX
PREFAB=SHARED/"prefabs/characters/female_urban_01.nprefab"

class FemaleUrbanHDCompositeTest(unittest.TestCase):
 def test_source_backed_volumetric_parts(self):
  audit=json.loads((VAR/"hd_import_audit.json").read_text("utf8"))
  self.assertEqual(audit["schema"],"northstar.character.high-definition-import.v1")
  self.assertEqual(audit["native_joint_count"],71)
  self.assertEqual(audit["vertex_count"],45831)
  self.assertEqual(audit["triangle_count"],63956)
  self.assertEqual(audit["part_count"],13)
  self.assertTrue(audit["light_crowd_impostor_removed"])
  self.assertFalse(audit["gpu_visual_verified"])
  parts={p["name"]:p for p in audit["parts"]}
  expected={"neck_skinned","hands_skinned",
    "face_skinned","face_details_skinned",
    "sweater_body_skinned","sweater_sleeves_skinned","sweater_trim_skinned",
    "vest_body_skinned","vest_trim_skinned",
    "jeans_skinned","sneakers_body_skinned","sneakers_details_skinned",
    "hair_skinned"}
  self.assertEqual(set(parts),expected)
  self.assertGreater(parts["face_skinned"]["vertices"],7000)
  self.assertGreater(parts["jeans_skinned"]["vertices"],4500)
  self.assertGreater(parts["sweater_body_skinned"]["vertices"],6000)
  self.assertGreater(parts["sneakers_body_skinned"]["vertices"],3500)
  self.assertGreater(parts["hair_skinned"]["vertices"],15000)
  for p in parts.values():
   self.assertGreater(p["triangles"],0)
   self.assertIn("hd_appearance.ymat@",p["material"])
   self.assertEqual(len(p["bounds_m"]),2)
   self.assertTrue(all(-1<x<2 for bound in p["bounds_m"] for x in bound))

 def test_hd_materials_original_normals_and_hair(self):
  materials=ET.parse(VAR/"materials/hd_appearance.ymat.xml").getroot()
  slots={}
  for m in materials.findall("Material"):
   self.assertNotIn(m.get("name"),slots)
   slots[m.get("name")]={t.get("slot"):t.get("ref")
                       for t in m.findall("Textures/Texture")}
  self.assertEqual(len(slots),13)
  self.assertEqual(slots["hair"],{"base_color":PREFIX+"textures/hd_appearance.ytd@hair_albedo"})
  self.assertIn("normal",slots["face"])
  self.assertIn("normal",slots["jeans"])
  self.assertIn("roughness",slots["sweater_body"])
  hair=next(m for m in materials.findall("Material") if m.get("name")=="hair")
  self.assertEqual(hair.find("Surface").get("blend"),"masked")
  self.assertAlmostEqual(float(hair.find("Surface").get("alpha_cutoff")),0.2)
  self.assertEqual(hair.find("Surface").get("two_sided"),"true")
  self.assertEqual((VAR/"materials/hd_appearance.ymat").read_bytes()[:4],b"NEF8")
  self.assertEqual((VAR/"textures/hd_appearance.ytd").read_bytes()[:4],b"NEF8")
  audit=json.loads((VAR/"hd_material_audit.json").read_text("utf8"))
  self.assertEqual(audit["texture_count"],18)
  self.assertTrue(audit["skin_and_face_original_normal_z_reconstructed"])
  self.assertFalse(audit["full_REDEngine_MLSetup_MLMask_material_parity"])
  self.assertEqual(audit["entries"]["jeans_albedo"]["resolution"],[2048,2048])
  self.assertEqual(audit["entries"]["vest_albedo"]["resolution"],[2048,2048])
  self.assertEqual(audit["entries"]["hair_albedo"]["resolution"],[1024,1024])
  self.assertTrue(audit["entries"]["hair_albedo"]["linear"] is False)
  self.assertTrue(audit["entries"]["face_normal"]["linear"])
  source=VAR/"source/high_definition/models"
  self.assertEqual(len(list(source.glob("*.glb"))),5)
  self.assertTrue((VAR/"source/hair/modern_bob.glb").exists())

 def test_profile_prefab_and_backups(self):
  profile=ET.parse(SHARED/"characters/female_urban_01/character.xml").getroot()
  attrs=profile.find("Resources").attrib
  self.assertEqual(attrs["model"],PREFIX+"models/female_urban_01.ydd")
  self.assertEqual(attrs["skeleton"],"characters/humanoid/skeletons/female_base.ymt")
  self.assertEqual(attrs["material"],PREFIX+"materials/hd_appearance.ymat")
  self.assertEqual(attrs["textures"],PREFIX+"textures/hd_appearance.ytd")
  self.assertEqual(attrs["assembly"],PREFIX+"assembly.json")
  prefab=PREFAB.read_text("utf8")
  self.assertIn("engine.model.animation",prefab)
  self.assertIn("female_urban_01.ydd",prefab)
  self.assertIn((PREFIX+"animations/idle.ycd@idle").encode().hex(),prefab)
  assembly=json.loads((VAR/"assembly.json").read_text("utf8"))
  self.assertEqual(assembly["quality"],"native-source-high-definition")
  self.assertEqual(len(assembly["parts"]),13)
  self.assertEqual(assembly["hairAttachedTo"],"Head")
  self.assertFalse(assembly["facialMorphAnimationSupported"])
  self.assertFalse(assembly["strandDynamicsSupported"])
  self.assertTrue((VAR/"models/female_body_base.ydd").is_file())
  self.assertTrue((VAR/"models/female_urban_01_crowd_legacy.ydd").is_file())
  self.assertTrue((ROOT.parent/"TMP/FemaleUrbanHD/backup_before_hd_install/models/female_urban_01.ydd").is_file())
  library=ET.parse(VAR/"animations/animations.xml").getroot()
  clips=library.findall("Animation")
  self.assertEqual(len(clips),12)
  self.assertTrue({'idle','walk','run','sprint','jump','fall','land_soft','land_medium','land_hard','walk_backward'}.issubset({c.get('name') for c in clips}))
  for clip in clips:
   data=(SHARED/clip.get("source")).read_bytes()
   self.assertEqual(struct.unpack_from("<H",data,6)[0],11)

if __name__=="__main__":unittest.main()

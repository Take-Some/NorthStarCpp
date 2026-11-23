"""Static NEF8 Scene V3 + public API acceptance for CharacterSwitchLab."""
import json
from pathlib import Path
import struct
import unittest
import xml.etree.ElementTree as ET

from tools.dev.scene_binary import read_nef8_scene_records
from tools.dev.scene_binary_v2 import read_records

ROOT=Path(__file__).resolve().parents[1]
PROJECT=ROOT.parent/"Projects/CharacterSwitchLab"
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"

class CharacterSwitchLabTest(unittest.TestCase):
    def test_project_descriptor(self):
        project=json.loads((PROJECT/"northstarcpp.project.json").read_text("utf8"))
        self.assertEqual(project["engine"],"NorthStarCpp")
        self.assertEqual(project["startup_scene"],"main.nscn")
        self.assertEqual(project["scripting"]["entry"],"scripts/main.js")
        self.assertEqual(project["providers"]["engine.physics"],"jolt")
        self.assertEqual(project["providers"]["engine.render"],"vulkan")

    def test_scene_contains_one_pawn_without_authored_mesh(self):
        data=(PROJECT/"main.nscn").read_bytes()
        self.assertEqual(data[:4],b"NEF8")
        self.assertEqual(struct.unpack_from("<H",data,12)[0],2)
        records=read_nef8_scene_records(data)
        self.assertEqual(records,read_records(data))
        names={}
        for kind,e,body in records:
            if kind==2:
                length=struct.unpack_from("<H",body)[0]
                names[e]=body[2:2+length].decode("utf8")
        self.assertEqual(names[1],"Demo Pawn")
        for name in ("PlayerController","CharacterMotor","Camera",
                     "Firing Range Floor","DirectionalLight","SkyLight"):
            self.assertIn(name,names.values())
        self.assertNotIn("SkeletalMesh",names.values())
        self.assertEqual(sum(n=="Demo Pawn" for n in names.values()),1)
        self.assertTrue(any(kind>=7 and entity==1 for kind,entity,_ in records))
        self.assertTrue(any(kind>=7 and entity==42 for kind,entity,_ in records))
        self.assertFalse(any(kind>=7 and entity==44 for kind,entity,_ in records))

    def test_assets_and_animation_bundles(self):
        # New native humanoid replaces the unsupported Abby base profile.
        profile=ET.parse(SHARED/"characters/female_urban_01/character.xml").getroot()
        self.assertEqual(profile.get("prefab"),
            "prefabs/characters/female_urban_01.nprefab")
        resources=profile.find("Resources")
        for role in ("model","skeleton","material","textures"):
            self.assertTrue((SHARED/resources.get(role)).is_file(),role)
        library=ET.parse(SHARED/resources.get("animationLibrary")).getroot()
        clips=library.findall("Animation")
        self.assertEqual({clip.get("name") for clip in clips},
            {"idle","walk_talk_back","walk_talk_right"})
        for clip in clips:
            self.assertTrue((SHARED/clip.get("source")).is_file())
        # Ellie and Isaac are optional comparison profiles. Their original
        # imports may not be installed in the current VFS.
        for name in ("ellie","isaac"):
            source=SHARED/f"characters/{name}/character.xml"
            if not source.is_file():continue
            other=ET.parse(source).getroot()
            self.assertEqual(other.get("prefab"),f"prefabs/characters/{name}.nprefab")

    def test_switching_script_and_ui(self):
        main=(PROJECT/"assets/scripts/main.js").read_text("utf8")
        config=(PROJECT/"assets/scripts/playerConfig.js").read_text("utf8")
        self.assertIn("Player.switchCharacter(",main)
        self.assertIn("Factory.script(PlayerCharacterVisual)",main)
        for key in ("Keys.Digit1","Keys.Digit2","Keys.Digit3",
                    "Keys.Numpad1","Keys.Numpad2","Keys.Numpad3"):
            self.assertIn(key,main)
        self.assertIn('initialMode:"third_person"',config)
        self.assertIn('enabled:false',config)
        self.assertIn("prefabs/characters/female_urban_01.nprefab",config)
        view=ET.parse(PROJECT/"assets/ui/character_lab.nui").getroot()
        self.assertEqual(view.attrib["version"],"3")
        text_ids={x.get("id") for x in view.findall(".//Text")}
        self.assertTrue({"active","details","status","controls"}.issubset(text_ids))

if __name__=="__main__":
    unittest.main()

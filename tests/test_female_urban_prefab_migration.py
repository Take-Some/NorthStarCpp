"""NorthStar native female avatar and project prefab migration QA."""
import json
from pathlib import Path
import struct
import unittest
import xml.etree.ElementTree as ET
import zlib

from blake3 import blake3
from tools.dev.scene_binary import read_nef8_scene_records
from tools.qa.migrate_legacy_character_prefabs import (
    BACKUPS, OLD_MODEL, OLD_PREFAB, NEW_MODEL, NEW_PREFAB,
    replace_binary_references
)

ROOT=Path(__file__).resolve().parents[1]
SHARED=ROOT/"engine/northstarcpp/resources/sharedAssets"
VARIANT="characters/humanoid/variants/female_urban_01"
SCENES=(
    "AbbyPistolDemo/main.nscn",
    "TerrainExplorerDemo/main.nscn",
    "CyberpunkRendererBenchmark/main.nscn",
    "CyberpunkRendererBenchmark/official_benchmark.nscn",
    "CyberpunkRendererBenchmark/stress.nscn",
    "CyberpunkRendererBenchmark/original_street.nscn",
    "CyberpunkRendererBenchmark/benchmark_elcoyote.nscn"
)

class NativeFemalePrefabMigrationTest(unittest.TestCase):
    def test_manifest_prefab_and_full_asset_dependencies(self):
        descriptor=json.loads((SHARED/VARIANT/"female_urban_01.character.json").read_text("utf8"))
        profile=ET.parse(SHARED/"characters/female_urban_01/character.xml").getroot()
        library=ET.parse(SHARED/VARIANT/"animations/animations.xml").getroot()
        self.assertEqual(descriptor["schema"],"northstar.character.v1")
        self.assertEqual(profile.get("prefab"),NEW_PREFAB.decode())
        self.assertEqual(profile.get("resourceOwner"),"humanoid")
        resources=profile.find("Resources")
        self.assertEqual(resources.get("model"),NEW_MODEL.decode())
        self.assertEqual(resources.get("skeleton"),"characters/humanoid/skeletons/female_base.ymt")
        self.assertEqual(resources.get("animationLibrary"),f"{VARIANT}/animations/animations.xml")
        for role in ("model","skeleton","material","textures","animationLibrary"):
            self.assertTrue((SHARED/resources.get(role)).is_file(),role)
        clips=library.findall("Animation")
        names={e.get("name") for e in clips}
        self.assertEqual(len(names),len(clips))
        self.assertTrue({"idle","walk","walk_backward","run","sprint","jump","fall","land_soft","land_medium","land_hard","walk_talk_back","walk_talk_right"} <= names)
        from tools.qa.extend_cp77_crowd_motion import CANDIDATES
        self.assertTrue(set(CANDIDATES) <= names)
        for clip in clips:self.assertTrue((SHARED/clip.get("source")).is_file())
        prefab=(SHARED/NEW_PREFAB.decode()).read_text("utf8")
        self.assertIn(NEW_MODEL.decode(),prefab)
        self.assertIn('northstar.animation.default',prefab)
        self.assertIn(f"{VARIANT}/animations/idle.ycd@idle".encode().hex(),prefab)

    def test_native_skinned_model_integrity(self):
        # The active assembled actor is clothed and has a real head.
        # The previous high-fidelity base-body is retained as an optional part.
        cases=(
            ("female_urban_01.ydd",13,45831,63956,"hd_appearance.ymat@"),
            ("female_body_base.ydd",12,7684,12784,"urban.ymat@")
        )
        for filename,parts,expected_vertices,expected_triangles,material_name in cases:
            with self.subTest(model=filename):
                file=SHARED/VARIANT/"models"/filename
                packed=file.read_bytes()
                self.assertEqual(packed[:4],b"NEF8")
                self.assertEqual(struct.unpack_from("<H",packed,6)[0],2)
                compressed,size=struct.unpack_from("<QQ",packed,16)
                body=zlib.decompress(packed[-compressed:],-15)
                self.assertEqual(len(body),size)
                self.assertEqual(blake3(body).digest(),packed[32:64])
                self.assertEqual(struct.unpack_from("<II",body,0),(4,1))
                start=struct.unpack_from("<Q",body,32)[0]
                count=struct.unpack_from("<I",body,56)[0]
                self.assertEqual(count,parts)
                self.assertEqual(struct.unpack_from("<II",body,start),(count,1))
                cursor=start+72
                vertices=triangles=0
                for _ in range(count):
                    _,matoff,nv,ni=struct.unpack_from("<4I",body,cursor)
                    self.assertEqual(struct.unpack_from("<II",body,cursor+40),(1,48))
                    material=body[120+matoff:body.index(bytes([0]),120+matoff)].decode("utf8")
                    self.assertIn(material_name,material)
                    self.assertEqual(ni%3,0)
                    cursor+=48
                    for v in range(nv):
                        position=struct.unpack_from("<3f",body,cursor+v*32)
                        self.assertTrue(all(-2.5<x<2.5 for x in position))
                        offset=cursor+nv*32+v*48
                        joints=list(struct.unpack_from("<4H",body,offset))+list(struct.unpack_from("<4H",body,offset+24))
                        weights=list(struct.unpack_from("<4f",body,offset+8))+list(struct.unpack_from("<4f",body,offset+32))
                        self.assertTrue(all(j<71 for j in joints))
                        self.assertTrue(all(0<=w<=1 for w in weights))
                        self.assertAlmostEqual(sum(weights),1.,delta=.01)
                    cursor+=nv*80+ni*4
                    vertices+=nv
                    triangles+=ni//3
                self.assertEqual(cursor,len(body))
                self.assertEqual((vertices,triangles),(expected_vertices,expected_triangles))

    def test_active_projects_use_only_new_prefab(self):
        for project in ("AbbyPistolDemo","TerrainExplorerDemo","CharacterSwitchLab"):
            path=ROOT.parent/"Projects"/project/"assets/scripts/playerConfig.js"
            content=path.read_bytes()
            self.assertIn(NEW_PREFAB,content)
            self.assertNotIn(OLD_PREFAB,content)
        lab=(ROOT.parent/"Projects/CharacterSwitchLab/assets/scripts/main.js").read_text("utf8")
        self.assertIn('id:"female_urban_01"',lab)
        self.assertNotIn('id:"abby"',lab)
        for rel in SCENES:
            current=ROOT.parent/"Projects"/rel
            records=read_nef8_scene_records(current.read_bytes())
            self.assertEqual(sum(NEW_PREFAB in payload or NEW_MODEL in payload for _,_,payload in records),2)
            self.assertFalse(any(OLD_MODEL in payload or OLD_PREFAB in payload for _,_,payload in records))
            backup=BACKUPS/"Projects"/current.relative_to(ROOT.parent/"Projects")
            if backup.is_file():
                old=read_nef8_scene_records(backup.read_bytes())
                self.assertEqual(len(old),len(records))
                for (kind,eid,prior),(new_kind,new_eid,after) in zip(old,records):
                    self.assertEqual((kind,eid),(new_kind,new_eid))
                    self.assertEqual(replace_binary_references(kind,prior),after)

if __name__=="__main__":
    unittest.main()

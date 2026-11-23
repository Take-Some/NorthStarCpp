"""Engine-wide native skeleton preset regression checks."""
import json
import unittest
from pathlib import Path
from tools.qa.import_cp77_humanoid_rigs import decode

ROOT=Path(__file__).resolve().parents[1]
ASSETS=ROOT/"engine/northstarcpp/resources/sharedAssets"
REGISTRY=ASSETS/"characters/skeleton_registry.json"
EXPECTED={
    "humanoid.male.base":"characters/humanoid/skeletons/male_base.ymt",
    "humanoid.female.base":"characters/humanoid/skeletons/female_base.ymt",
    "humanoid.male.large":"characters/humanoid/skeletons/male_large.ymt",
    "character.abby":"characters/abby/models/abby.ymt",
}

class RegistryTests(unittest.TestCase):
    def test_only_engine_native_ids_and_paths(self):
        doc=json.loads(REGISTRY.read_text(encoding="utf-8"))
        self.assertEqual(doc["schema"],"northstar.skeleton-registry.v1")
        entries=doc["skeletons"]
        self.assertEqual({x["id"] for x in entries},set(EXPECTED))
        for row in entries:
            self.assertEqual(row["asset"],EXPECTED[row["id"]])
            self.assertNotIn("cp77",row["id"].lower())
            self.assertNotIn("cp77",row["asset"].lower())
            self.assertNotIn("tlou2",row["id"].lower())
            self.assertNotIn("..",row["asset"])
            self.assertFalse(row["mesh_skin_binding_verified"])
            self.assertFalse(row["gpu_skinning_verified"])
            if row.get("available",True):
                self.assertTrue((ASSETS/row["asset"]).is_file(),row["id"])
                self.assertEqual((ASSETS/row["asset"]).read_bytes()[:4],b"NEF8")
        self.assertEqual(sum(x["source_bind_pose_verified"] for x in entries),3)

    def test_native_humanoid_skeletons_have_seventy_one_joints(self):
        for id,path in EXPECTED.items():
            if id=="character.abby":continue
            self.assertEqual(len(decode((ASSETS/path).read_bytes()).findall("./Skeleton/Joint")),71,id)

    def test_abby_reference_is_staged_when_source_missing(self):
        catalog=json.loads(REGISTRY.read_text(encoding="utf-8"))
        abby=next(x for x in catalog["skeletons"] if x["id"]=="character.abby")
        descriptor=ASSETS/"characters/abby/abby.character.json"
        if descriptor.exists():
            original=json.loads(descriptor.read_text(encoding="utf-8"))
            self.assertEqual(abby["asset"],original["skeleton"])
        self.assertEqual(abby["available"],(ASSETS/abby["asset"]).is_file())
        self.assertFalse(abby["source_bind_pose_verified"])


if __name__=="__main__":
    unittest.main()

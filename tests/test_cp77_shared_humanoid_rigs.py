"""Verify reusable NorthStar humanoid skeletons are byte-identical to RED4 imports."""
import hashlib
import json
import unittest
from tools.qa.install_cp77_shared_humanoid_rigs import CATALOG, SHARED, DEST, SRC, RIGS, install
from tools.qa.import_cp77_humanoid_rigs import convert, decode

class SharedRigTests(unittest.TestCase):
    def test_original_sources_and_shared_assets(self):
        catalog=json.loads(CATALOG.read_text(encoding="utf-8"))
        self.assertEqual({x["id"] for x in catalog["rigs"]},set(RIGS))
        for entry in catalog["rigs"]:
            slug=entry["id"]
            expected,proof=convert(SRC/slug/(slug+".rig.json"),slug)
            shared=(SHARED/(slug+".ymt")).read_bytes()
            self.assertEqual(shared,expected)
            self.assertEqual((DEST/(slug+".ymt")).read_bytes(),shared)
            self.assertEqual(entry["native_sha256"],hashlib.sha256(shared).hexdigest())
            self.assertEqual(entry["source_sha256"],proof["original_sha256"])
            self.assertEqual(len(decode(shared).findall("./Skeleton/Joint")),71)
            self.assertFalse(entry["mesh_skin_binding_verified"])
            self.assertFalse(entry["gpu_skinning_verified"])
    def test_idempotence(self):
        self.assertTrue(all(x["installed_in_shared_assets"] for x in install(apply=False)["rigs"]))

if __name__=="__main__":
    unittest.main()

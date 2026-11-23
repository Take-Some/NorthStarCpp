"""Verify native NorthStar humanoid YMTs preserve original skeleton payloads."""
import hashlib
import json
import struct
import unittest

from tools.qa.import_cp77_humanoid_rigs import SRC, DEST, convert, decode
from tools.qa.install_native_humanoid_skeletons import (
    ASSETS, PRESETS, REGISTRY, NATIVE_ROOT, native_ymt, install
)


class NativeHumanoidSkeletonTests(unittest.TestCase):
    def test_source_joint_hierarchy_is_preserved(self):
        catalog=json.loads(REGISTRY.read_text(encoding="utf-8"))
        by_id={record["id"]:record for record in catalog["skeletons"]}
        for slug, preset_id, name in PRESETS:
            source, evidence=convert(SRC/slug/(slug+".rig.json"),slug)
            expected_path="characters/humanoid/skeletons/"+name
            native=native_ymt(source,expected_path)
            self.assertEqual((NATIVE_ROOT/name).read_bytes(),native)
            self.assertEqual((DEST/(slug+".ymt")).read_bytes(),source)
            self.assertEqual(source[32:64],native[32:64])  # exact XML payload
            self.assertEqual(len(decode(native).findall("./Skeleton/Joint")),71)
            self.assertEqual(by_id[preset_id]["asset"],expected_path)
            self.assertEqual(by_id[preset_id]["source_sha256"],evidence["original_sha256"])
            self.assertEqual(by_id[preset_id]["native_sha256"],hashlib.sha256(native).hexdigest())
            compressed=struct.unpack_from("<Q",native,16)[0]
            metadata=json.loads(native[64:-compressed].decode("utf-8"))
            self.assertEqual(metadata["logical_path"],expected_path)
            self.assertTrue(by_id[preset_id]["source_hierarchy_verified"])
            self.assertTrue(by_id[preset_id]["source_bind_pose_verified"])
            self.assertFalse(by_id[preset_id]["mesh_skin_binding_verified"])
            self.assertFalse(by_id[preset_id]["gpu_skinning_verified"])

    def test_installer_is_idempotent(self):
        status=install(apply=False)
        self.assertTrue(status["installed"])
        self.assertEqual(set(status["skeletons"]),{
            "humanoid.male.base","humanoid.female.base",
            "humanoid.male.large","character.abby"
        })


if __name__=="__main__":
    unittest.main()

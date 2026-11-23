"""Regression tests for private ICE reload source audit (no game data embedded)."""
import hashlib
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "dev"))
from audit_abby_reload_ice import audit, inspect, MAGIC


class AbbyReloadIceAuditTests(unittest.TestCase):
    def test_valid_structural_source(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / "sample.iceanim"
            blob = bytearray(96)
            blob[:4] = MAGIC
            struct.pack_into("<IHH", blob, 8, len(blob), 6, 55)
            struct.pack_into("<f", blob, 44, 1/30)
            path.write_bytes(blob)
            entry = {"name": "sample", "bytes": len(blob), "sha256": hashlib.sha256(blob).hexdigest()}
            result = inspect(path, entry)
            self.assertEqual(result["header_count_unverified"], 55)
            self.assertEqual(result["status"], "compressed_ICE_verified_not_decoded")
            blob[-1] ^= 1
            path.write_bytes(blob)
            with self.assertRaisesRegex(ValueError, "hash mismatch"):
                inspect(path, entry)

    def test_rejects_incomplete_coordinated_group(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            blob = bytearray(96)
            blob[:4] = MAGIC
            struct.pack_into("<IHH", blob, 8, len(blob), 6, 55)
            struct.pack_into("<f", blob, 44, 1/30)
            filename = "reload-part.iceanim"
            (root / filename).write_bytes(blob)
            (root / "manifest.json").write_text(json.dumps({
                "schema": "northstar.tlou2r.abby_pistol_reload_ice.v1",
                "clips": [{
                    "name": "reload-part", "file": filename, "bytes": len(blob),
                    "sha256": hashlib.sha256(blob).hexdigest()
                }]
            }))
            with self.assertRaisesRegex(ValueError, "Incomplete"):
                audit(root)

    def test_private_original_pak_and_ymt_if_available(self):
        root = Path(__file__).resolve().parents[1]
        folder = root / "out/build/private_tlou2/abby_pistol_reload_ice"
        pak = root / "out/build/private_tlou2/animation/anim-player-gun-abby.pak"
        ymt = root / "engine/northstarcpp/resources/sharedAssets/characters/abby/models/abby.ymt"
        if not (folder.is_dir() and pak.is_file() and ymt.is_file()):
            self.skipTest("Licensed private source data not installed")
        result = audit(folder, pak, ymt)
        self.assertEqual(result["source_pak_links_verified"], 11)
        self.assertEqual(result["rig"]["joint_count"], 1033)
        self.assertFalse(result["rig"]["ice_channel_joint_mapping_verified"])
        self.assertEqual(result["decoded_joint_tracks"], 0)


if __name__ == "__main__":
    unittest.main()

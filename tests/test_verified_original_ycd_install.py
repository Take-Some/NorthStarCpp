"""Installer safety tests with SYNTHETIC in-memory fixtures only.

These small test files do NOT represent original TLOU2 motion and are never
written into the game's actual runtime sharedAssets directory.
"""
from __future__ import annotations

import json
import struct
import tempfile
from pathlib import Path
import unittest
import zlib
from blake3 import blake3

from tools.dev import install_character_ycd as installer

def fixture_ycd(logical:str,format_:str, variant:bytes=b'')->bytes:
    body=b"synthetic-test-fixture"+variant
    packed=zlib.compress(body,level=9,wbits=-15)
    meta={"logical_path":logical,"source_format":format_}
    if format_=="ICE":meta["source_ice_sha256"]="0"*64
    header=bytearray(64)
    header[:4]=b"NEF8"
    struct.pack_into("<BBHHHIQQ",header,4,2,6,11,7,2,1,len(packed),len(body))
    header[32:64]=blake3(body).digest()
    return bytes(header)+json.dumps(meta).encode("utf8")+packed

class OriginalInstallTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory(prefix="northstar-original-install-")
        self.addCleanup(self.tmp.cleanup)
        base=Path(self.tmp.name)
        self.prev_assets=installer.ASSETS
        self.prev_raw=installer.RAW
        installer.ASSETS=base/"assets"
        installer.RAW=base/"private-original-sources"
        self.addCleanup(self.restore_globals)
        self.catalog=installer.ASSETS/"ellie/animations/animations.xml"
        self.catalog.parent.mkdir(parents=True)
        self.catalog.write_text(
            '<?xml version="1.0" encoding="utf-8"?>\n'
            '<Animations><Animation name="idle" source="idle.ycd" clip="idle" /></Animations>',
            encoding="utf8")
        self.ycd=self.catalog.parent/"idle.ycd"
        self.new=fixture_ycd("characters/ellie/animations/idle.ycd","ICE")
        self.info={"joint_tracks":1,"frames":301}

    def restore_globals(self):
        installer.ASSETS=self.prev_assets
        installer.RAW=self.prev_raw

    def test_verified_original_can_replace_authored_with_private_backup(self):
        self.old=fixture_ycd("characters/ellie/animations/idle.ycd",
                             "northstar.authored.ik-curves.v3")
        self.ycd.write_bytes(self.old)
        installer.execute({("ellie","idle"):(self.new,self.info)},apply=True)
        self.assertEqual(self.ycd.read_bytes(),self.new)
        archive=installer.RAW/"authored_backup_before_original/ellie/idle.ycd"
        self.assertEqual(archive.read_bytes(),self.old)
        self.assertFalse(list(self.catalog.parent.glob("*.partial")))

    def test_unrecognized_original_is_not_overwritten(self):
        self.old=fixture_ycd("characters/ellie/animations/idle.ycd","ICE",b"-other")
        self.ycd.write_bytes(self.old)
        self.old_catalog=self.catalog.read_bytes()
        with self.assertRaisesRegex(FileExistsError,"non-fallback"):
            installer.execute({("ellie","idle"):(self.new,self.info)},apply=True)
        self.assertEqual(self.ycd.read_bytes(),self.old)
        self.assertEqual(self.catalog.read_bytes(),self.old_catalog)

    def test_dryrun_does_not_replace_or_backup(self):
        self.old=fixture_ycd("characters/ellie/animations/idle.ycd",
                             "northstar.authored.curves.v1")
        self.ycd.write_bytes(self.old)
        installer.execute({("ellie","idle"):(self.new,self.info)},apply=False)
        self.assertEqual(self.ycd.read_bytes(),self.old)
        self.assertFalse(installer.RAW.exists())

    def test_procedural_data_cannot_masquerade_as_original(self):
        candidate=fixture_ycd("characters/ellie/animations/idle.ycd",
                              "northstar.authored.ik-curves.v3")
        with self.assertRaisesRegex(ValueError,"source-verified"):
            installer.execute({("ellie","idle"):(candidate,self.info)},apply=True)
        self.assertFalse(self.ycd.exists())

if __name__=="__main__":
    unittest.main()

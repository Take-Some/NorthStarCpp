"""Original TLOU2 source provenance and fail-closed native conversion tests."""
from pathlib import Path
import json
import tempfile
import unittest

from tools.dev.prepare_original_animation_import import (
    EXACT_ELLIE,prepare,install_verified,
)

class ExactOriginalAnimationQueueTests(unittest.TestCase):
    def test_source_bindings_are_real_ice(self):
        report=prepare()
        self.assertEqual(report["decoded_original_joint_frames"],0)
        self.assertEqual(report["installed_original_ycd"],0)
        self.assertEqual(set(report["ellie_requested_originals"]),set(EXACT_ELLIE))
        for state,source in report["ellie_requested_originals"].items():
            self.assertEqual(source["decode_status"],"compressed_ICE_not_decoded")
            self.assertEqual(source["ycd_status"],"not_created")
            self.assertTrue(Path(source["source_file"]).is_file())
            self.assertGreater(source["frames"],1)
            self.assertEqual(source["fps"],30)

    def test_nonexistent_decoder_cannot_replace_runtime_animation(self):
        class Options:
            def __init__(self,decoded):
                self.decoded=decoded
                self.require=("idle","walk","run","sprint","jump","fall")
                self.apply=True
        report=prepare()
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(ValueError,"No decoded"):
                install_verified(Options(Path(directory)),report)

if __name__=="__main__":
    unittest.main()

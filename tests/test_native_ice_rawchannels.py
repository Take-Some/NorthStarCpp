"""Regression tests for verified ORIGINAL PAK raw-channel f16 decoder.

No procedural motion and no YCD output. Decoded samples must be faithful to
the half-precision arrays stored in the PAK, frame-by-frame.
"""
from __future__ import annotations
from pathlib import Path
import math,struct,unittest

from tools.native_ice_rawchannels import (
    read_native_rawchannels,NativeRawChannelError,DEFAULT_PAK,ROOT
)
from tools.native_pak import NaughtyDogPak

SCENES=(
 (ROOT/"out/tlou2_native/extracted/sp-common/anim-ellie-player-mm-explore.pak",
  (("ellie-mm-explore-idle",301,6,4),
   ("ellie-mm-explore-walk-loop-fw",124,6,4),
   ("ellie-mm-explore-run-loop-fw",71,6,4),
   ("ellie-mm-explore-sprint-loop-fw",126,5,4))),
 (ROOT/"out/tlou2_native/extracted/world-forward-base/anim-fob-finding-isaac.pak",
  (("fob-finding-isaac-isaac-torture-idle--male",81,9,8),))
)

class RawChannelDecoderTest(unittest.TestCase):
    def test_native_ice_source_samples(self):
        for path,clips in SCENES:
            if not path.exists():
                self.skipTest("Original local Naughty Dog PAK not installed")
            pak=NaughtyDogPak(path)
            for name,frames,channels,decoded in clips:
                with self.subTest(clip=name):
                    doc=read_native_rawchannels(pak,name)
                    self.assertFalse(doc["fully_decoded_ice"])
                    self.assertFalse(doc["skeleton_ycd_ready"])
                    self.assertEqual(doc["frame_count"],frames)
                    self.assertEqual(doc["total_channels"],channels)
                    self.assertEqual(doc["decoded_raw_channels"],decoded)
                    self.assertEqual(len(doc["channels"]),channels)
                    self.assertEqual(len(set(x["channel_hash"] for x in doc["channels"])),channels)
                    for c in doc["channels"]:
                        if c["kind"]!="unsupported_raw_encoding":
                            self.assertEqual(len(c["samples"]),frames)
                            self.assertLess(c["max_quaternion_unit_error"],0.015)
                            self.assertEqual(len(c["samples"][0]),10)
                            f16=c["source_float_precision"]=="IEEE754 binary16"
                            scalar="e" if f16 else "f"
                            width=2 if f16 else 4
                            pos=c["source_data_offset"]
                            first=c["samples"][0]
                            stored=(*first[3:7],*first[0:3],*first[7:10])
                            self.assertEqual(
                                struct.pack("<10"+scalar,*stored),
                                pak.data[pos:pos+10*width])
                            comps=c["animated_components"]
                            stride=width*(4*comps["quaternion"]+
                                          3*comps["translation"])
                            self.assertEqual(
                                c["original_qt_scale_bytes"],
                                10*width+(frames-1)*stride)
                            self.assertEqual(len(c["raw_sample_sha256"]),64)
                            # Independently pack the final dynamic sample.
                            if frames>1:
                                final=c["samples"][-1]
                                moving=(
                                    list(final[3:7]) if comps["quaternion"] else []
                                )+(
                                    list(final[0:3]) if comps["translation"] else []
                                )
                                encoded=struct.pack("<"+str(len(moving))+scalar,
                                                    *moving) if moving else b""
                                at=pos+10*width+(frames-2)*stride
                                self.assertEqual(
                                    pak.data[at:at+len(encoded)],encoded)
                        else:
                            self.assertIsNone(c["samples"])
                            self.assertEqual(c["sample_count"],0)

    def test_absent_clip_is_rejected(self):
        if not DEFAULT_PAK.exists():
            self.skipTest("Original local PAK not installed")
        pak=NaughtyDogPak(DEFAULT_PAK)
        with self.assertRaises(NativeRawChannelError):
            read_native_rawchannels(pak,"nonexistent-native-test-clip")

if __name__=="__main__":
    unittest.main()

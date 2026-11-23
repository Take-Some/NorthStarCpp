"""Source-exact YCD v4 regression on original installed TLOU2 PAKs."""
import hashlib
import json
from pathlib import Path
import unittest
from tools.native_pak import NaughtyDogPak
from tools.native_ice_rawchannels import read_native_rawchannels
from tools.native_rawchannels_to_ycd import ROOT,OUT,SOURCES,build,unpack

class NativeRawYcdTests(unittest.TestCase):
 def test_staged_original_ycd_matches_original_source_channels(self):
  for slug,(filename,clips) in SOURCES.items():
   pak=NaughtyDogPak(ROOT/filename)
   for role,clip in clips.items():
    with self.subTest(actor=slug,clip=role):
     original=read_native_rawchannels(pak,clip)
     blob,record=build(original,slug,role)
     destination=OUT/slug/(role+".ycd")
     self.assertTrue(destination.is_file())
     self.assertEqual(destination.read_bytes(),blob)
     meta,ids,tracks,frames=unpack(blob)
     self.assertEqual(frames,original["frame_count"])
     self.assertEqual(meta["source_ice_sha256"],original["original_ice_sha256"])
     self.assertEqual(meta["source_pak_sha256"],original["original_pak_sha256"])
     self.assertEqual(ids,[int(c["channel_hash"],16) for c in original["channels"]
                           if c["samples"] is not None])
     self.assertEqual(tracks,[c["samples"] for c in original["channels"]
                              if c["samples"] is not None])
     self.assertFalse(meta["playable"])
     self.assertFalse(meta["fully_decoded_ice"])
     self.assertEqual(meta["joint_binding"],"unverified")

 def test_no_source_archive_is_runtime_ycd(self):
  manifest=json.loads((OUT/"manifest.json").read_text("utf8"))
  self.assertEqual(len(manifest["clips"]),5)
  self.assertFalse(manifest["playable"])
  self.assertFalse(manifest["full_body_ycd"])
  runtime=(ROOT/"engine/northstarcpp/resources/sharedAssets").resolve()
  for item in manifest["clips"]:
   self.assertFalse(Path(item["output"]).resolve().is_relative_to(runtime))
   self.assertFalse(item["playable"])

 def test_no_forged_bone_ids_or_ycd_v3_playback(self):
  original=read_native_rawchannels(
   NaughtyDogPak(ROOT/SOURCES["ellie"][0]),"ellie-mm-explore-idle")
  data,_=build(original,"ellie","idle")
  meta,hashes,values,frames=unpack(data)
  self.assertEqual(set(hashes),
   {int(c["channel_hash"],16) for c in original["channels"] if c["samples"]})
  # The actual Player YCD parser accepts only v2/v3, never v4.
  import struct,zlib
  z=struct.unpack_from("<Q",data,16)[0]
  body=zlib.decompress(data[-z:],-15)
  self.assertEqual(struct.unpack_from("<I",body,0)[0],4)

if __name__=="__main__":unittest.main()

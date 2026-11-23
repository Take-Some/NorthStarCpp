"""Validate every staged source-derived NorthStar YCD against manifest.

No gameplay identity is implied. All 1,639 original RAWCHANNELS bundles
must be valid authenticated NEF8/YCD v4 with accurate original track counts.
"""
import hashlib,json,unittest
from tools.native_rawchannels_to_ycd import OUT,unpack

class OriginalYcdLibraryTests(unittest.TestCase):
 def test_library_manifest_all_files(self):
  root=OUT/"library"
  listing=json.loads((root/"manifest.json").read_text("utf8"))
  stats=listing["summary"]
  self.assertFalse(listing["playable"])
  self.assertFalse(listing["full_ice_decoded"])
  self.assertEqual(stats["files"],len(listing["files"]))
  self.assertEqual(stats["files"],1639)
  self.assertEqual(stats["channels"],9225)
  self.assertEqual(stats["keyframes"],661805)
  channels=0
  frames_count=0
  for item in listing["files"]:
   path=(root/item["file"]).resolve()
   self.assertTrue(path.is_relative_to(root.resolve()))
   data=path.read_bytes()
   self.assertEqual(hashlib.sha256(data).hexdigest(),
                    item["output_ycd_sha256"])
   meta,hashes,samples,frames=unpack(data)
   self.assertEqual(frames,item["frames"])
   self.assertEqual(len(hashes),item["raw_channels"])
   self.assertEqual(meta["source_ice_sha256"],item["source_ice_sha256"])
   self.assertEqual(meta["original_clip"],item["original_clip"])
   self.assertFalse(meta["playable"])
   self.assertFalse(meta["fully_decoded_ice"])
   self.assertEqual(meta["joint_binding"],"unverified")
   self.assertEqual([len(x) for x in samples],[frames]*len(hashes))
   channels+=len(hashes)
   frames_count+=frames*len(hashes)
  self.assertEqual(channels,stats["channels"])
  self.assertEqual(frames_count,stats["keyframes"])

if __name__=="__main__":unittest.main()

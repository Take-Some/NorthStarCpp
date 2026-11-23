"""Original actor-qualified Isaac cinematic YCD source data acceptance."""
from __future__ import annotations
import hashlib,json,struct,unittest
from pathlib import Path
from tools.native_pak import NaughtyDogPak
from tools.native_ice_rawchannels import read_native_rawchannels
from tools.native_rawchannels_to_ycd import unpack
from tools.dev.extract_confirmed_isaac_cinematic_channels import DEST, DEFAULT_SOURCE

class ConfirmedIsaacCinematicSourceTests(unittest.TestCase):
 def test_all_verified_actor_records_and_6_staged_ycd(self):
  report=json.loads((DEST/"manifest.json").read_text("utf8"))
  self.assertEqual(report["verified_original_actor_records"],18)
  self.assertEqual(report["staged_nonplayable_ycd"],6)
  self.assertFalse(report["full_original_skeleton_decoded"])
  self.assertEqual(sum(x["status"]=="source_rawchannels_ycd_v4_staged"
                       for x in report["staged_clips"]),6)
  self.assertEqual(sum(x["status"]=="source_requires_cinematic_stream_decoder"
                       for x in report["staged_clips"]),12)
  pak_cache={}
  count=0;tracks=0
  for row in report["staged_clips"]:
   pak=Path(row["source_scene_pak"])
   if pak not in pak_cache:pak_cache[pak]=NaughtyDogPak(pak)
   source=pak_cache[pak]
   self.assertTrue(row["source_anim_reference"].startswith("isaac="))
   self.assertEqual(sum(x["name"]==row["source_anim_reference"]
                        for x in source.typed("ANIM")),1)
   if "output_ycd" not in row:continue
   data=Path(row["output_ycd"]).read_bytes()
   self.assertEqual(hashlib.sha256(data).hexdigest(),row["ycd_sha256"])
   original=read_native_rawchannels(source,row["source_anim_reference"])
   metadata,hashes,values,frames=unpack(data)
   native=[x for x in original["channels"] if x["samples"] is not None]
   self.assertEqual(frames,original["frame_count"])
   self.assertEqual(frames,1)
   self.assertEqual(metadata["original_clip"],row["source_anim_reference"])
   self.assertEqual(metadata["source_ice_sha256"],original["original_ice_sha256"])
   self.assertEqual(metadata["source_pak_sha256"],original["original_pak_sha256"])
   self.assertEqual(hashes,[int(x["channel_hash"],16) for x in native])
   self.assertEqual(values,[x["samples"] for x in native])
   self.assertFalse(metadata["playable"])
   count+=1;tracks+=len(hashes)
  self.assertEqual(count,6)
  self.assertEqual(tracks,38)
if __name__=="__main__":unittest.main()

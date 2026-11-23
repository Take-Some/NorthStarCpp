"""Validate original cinematic embedded ICE index against all six STM bytes."""
import hashlib,json,unittest
from pathlib import Path
from tools.native_ice_header import parse_header
from tools.dev.index_isaac_cinematic_ice_streams import OUTPUT

class IsaacOriginalCinematicStreamIndexTests(unittest.TestCase):
 def test_all_indexed_compressed_ice_chunks_are_source_exact(self):
  report=json.loads(OUTPUT.read_text("utf8"))
  self.assertEqual(report["totals"]["source_streams"],6)
  self.assertEqual(report["totals"]["verified_ice_chunks"],2950)
  self.assertEqual(report["totals"]["rejected_candidates"],0)
  self.assertFalse(report["clip_actor_binding_verified"])
  self.assertFalse(report["full_body_ice_decoded"])
  chunks=0;total_bytes=0
  for stream in report["streams"]:
   source=Path(stream["source_stm"]).read_bytes()
   self.assertEqual(hashlib.sha256(source).hexdigest(),stream["source_sha256"])
   last=0
   for row in stream["chunks"]:
    offset=row["stream_offset"]
    size=row["compressed_ice_bytes"]
    self.assertGreaterEqual(offset,last)
    self.assertLessEqual(offset+size,len(source))
    chunk=source[offset:offset+size]
    self.assertEqual(hashlib.sha256(chunk).hexdigest(),row["source_ice_sha256"])
    header=parse_header(chunk)
    self.assertEqual(header["kind"],"compressed_ice_clip")
    self.assertEqual(header["frame_count"],row["frame_count"])
    self.assertEqual(header["codec_version"],row["ice_codec_version"])
    self.assertEqual(row["scene_actor_binding"],"not_yet_verified")
    self.assertEqual(row["skeletal_frames_decoded"],0)
    last=offset+size
    chunks+=1;total_bytes+=size
  self.assertEqual(chunks,2950)
  self.assertEqual(total_bytes,report["totals"]["compressed_ice_bytes"])
if __name__=="__main__":unittest.main()

"""Every extracted original Isaac ICE must match its actor-bound STM source."""
from collections import Counter
import hashlib
import json
from pathlib import Path
import unittest

from tools.dev.extract_isaac_original_stm_ice import DEST,read_stm_pages
from tools.native_ice_header import parse_header

class VerifiedIsaacActorIceTests(unittest.TestCase):
    def test_272_isaac_motion_sources_and_every_source_byte(self):
        manifest=json.loads((DEST/"manifest.json").read_text("utf8"))
        self.assertTrue(manifest["source_actor_binding_verified"])
        self.assertTrue(manifest["extracted"])
        self.assertFalse(manifest["ice_skeletal_tracks_decoded"])
        self.assertFalse(manifest["playable_skeletal_ycd"])
        self.assertEqual(manifest["source_streams"],6)
        self.assertEqual(manifest["original_isaac_ice_clips"],272)
        self.assertEqual(manifest["original_isaac_total_compressed_bytes"],20534800)
        self.assertEqual(manifest["actor_hashes"],["0e639a08"])
        self.assertTrue(manifest["actor_hash_matches_source_joint_hierarchy"])
        self.assertEqual(manifest["source_skeleton_joint_count"],757)
        from tools.native_pak import NaughtyDogPak
        skel=NaughtyDogPak(Path(manifest["source_skeleton_pak"]))
        self.assertEqual(hashlib.sha256(skel.data).hexdigest(),
                         manifest["source_skeleton_pak_sha256"])
        self.assertEqual(skel.u32(skel.typed("JOINT_HIERARCHY")[0]["offset"]+0x34),
                         0x0e639a08)
        seen=set()
        segments=Counter()
        streams={}
        for clip in manifest["clips"]:
            name=clip["original_anim_name"]
            self.assertTrue(name.startswith("isaac="))
            self.assertEqual(clip["actor"],"isaac")
            self.assertEqual(clip["actor_hash"],"0e639a08")
            key=(clip["source_stm"],clip["page_offset"])
            self.assertNotIn(key,seen)
            seen.add(key)
            source=Path(clip["source_stm"])
            if source not in streams:
                streams[source]=source.read_bytes()
            content=streams[source]
            self.assertEqual(hashlib.sha256(content).hexdigest(),
                             clip["original_source_sha256"])
            p=clip["ice_offset"]
            b=clip["ice_bytes"]
            extracted=Path(clip["output_ice"]).read_bytes()
            self.assertEqual(extracted,content[p:p+b])
            self.assertEqual(hashlib.sha256(extracted).hexdigest(),clip["ice_sha256"])
            h=parse_header(extracted)
            self.assertEqual(h["kind"],"compressed_ice_clip")
            self.assertEqual(h["codec_version"],clip["ice_codec_version"])
            self.assertEqual(h["frame_count"],clip["frame_count"])
            self.assertFalse(clip["playable_skeletal_ycd"])
            segments[clip["scene_segment"]]+=1
        self.assertEqual(dict(segments),
                         {"010":86,"020":34,"030":41,"040":31,"050":46,"060":34})

    def test_original_stm_page_directory_maps_all_actors(self):
        manifest=json.loads((DEST/"manifest.json").read_text("utf8"))
        sources=sorted({Path(x["source_stm"]) for x in manifest["clips"]})
        self.assertEqual(len(sources),6)
        all_ice=0
        for source in sources:
            rows=read_stm_pages(source)
            self.assertTrue(all(row["original_anim_name"].split("=")[0]
                                ==row["actor"] for row in rows))
            self.assertEqual(sum(row["actor"]=="isaac" for row in rows),
                             sum(row["source_stm"]==str(source.resolve())
                                 for row in manifest["clips"]))
            all_ice+=len(rows)
        self.assertEqual(all_ice,2950)

if __name__=="__main__":unittest.main()

"""Regression on exact-source inventory, v4 parity and playable acceptance."""
import json
import unittest
from pathlib import Path
from tools.dev.original_animation_transfer_acceptance import (
    analyze, ROLES, LIBRARY,
)

class OriginalTransferAcceptanceTests(unittest.TestCase):
 def test_every_original_entry_accounted_for(self):
  state=analyze()
  self.assertEqual(state["source_library_parity_status"],"PASS")
  self.assertEqual(state["source_original_anim_total"],1667)
  self.assertEqual(state["source_original_anim_unconverted"],28)
  self.assertEqual(state["source_library_verified_ycd"],1639)
  self.assertEqual(state["source_library_verified_trs_channels"],9225)
  self.assertEqual(state["source_library_verified_samples"],661805)
  self.assertEqual(state["source_library_reencoded_bytes"],9181778)
  self.assertEqual(state["source_original_anim_total"],
                   state["source_library_verified_ycd"]+
                   state["source_original_anim_unconverted"])
 def test_missing_ice_body_and_binding_are_not_falsely_playable(self):
  state=analyze()
  self.assertEqual(state["original_actor_specific_isaac_anim_refs"],18)
  self.assertEqual(state["isaac_actor_specific_cinematic_ycd_v4"],6)
  self.assertEqual(state["isaac_multiactor_stm_ice_chunks_verified"],2950)
  self.assertTrue(state["isaac_stm_actor_binding_verified"])
  self.assertTrue(state["isaac_original_joint_hierarchy_actor_hash_verified"])
  self.assertEqual(state["isaac_actor_bound_original_ice_clips"],272)
  self.assertEqual(state["isaac_actor_bound_compressed_ice_bytes"],20534800)
  self.assertTrue(state["isaac_actor_bound_ice_all_codec_v6"])
  self.assertFalse(state["isaac_original_gameplay_locomotion_verified"])
  self.assertEqual(state["status"],"BLOCKED_FULL_ICE_AND_BINDING")
  self.assertEqual(state["playable_roles_required"],32)
  self.assertEqual(state["playable_roles_passed"],0)
  self.assertEqual(len(state["roles"]),2*len(ROLES))
  self.assertFalse(any(x["playable_original_ycd_verified"] for x in state["roles"]))
  self.assertEqual(state["verified_primary_source_joint_counts"],
                   {"ellie":520,"isaac":430})
 def test_all_source_channels_remain_outside_game_runtime(self):
  runtime=(Path(__file__).resolve().parents[1]/
    "engine/northstarcpp/resources/sharedAssets").resolve()
  self.assertFalse(LIBRARY.resolve().is_relative_to(runtime))
  data=json.loads((LIBRARY/"manifest.json").read_text("utf8"))
  self.assertFalse(data["playable"])
  self.assertFalse(data["full_ice_decoded"])
  self.assertEqual(len(data["unconverted_original_anims"]),28)
if __name__=="__main__":unittest.main()

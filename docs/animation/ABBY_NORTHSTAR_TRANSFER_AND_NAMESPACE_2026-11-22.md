# Abby animation transfer — NorthStar-native asset namespace
Date: 2026-11-22

## Scope and release rule

Imported playable assets in `sharedAssets/characters/abby` must not
reference the originating game's title, publisher, archive filenames,
asset-compiler protocols, original project location or developer workstation.
The original source details are retained separately in **private**, non-shipping
`out/tlou2_native/abby_original/` manifests. Removing source references
from a *runtime asset* does **not** remove obligations or change the legal
rights associated with third-party data.

Original clip names and stable animation IDs are preserved where renaming
would break current Player graphs, scripting, serialized scenes or IK markers.
A public alias table will be preferable before later renaming those identifiers.

## Verified input and skeleton

- Existing source set: 22 local original animation PAK banks and 1,729
  complete compressed ICE clip buffers, plus separate streaming descriptors.
- Source RAWCHANNELS: 1,732 ANIM entries inspected; **1,647** successfully
  cooked, **12,400** source channel streams and **856,749** Q/T/S frame
  samples compared byte-for-byte with their source data.
- Remaining: **71** entries have no supported RAWCHANNELS, **14** source
  entries are not accepted by the source codec/stream decoder.
- The local Abby source hierarchy has **1,033** joints, exactly matching
  the imported YMT joint names and parent indices.
- **485** primary source-authored Q/T/S bind transforms match the YMT
  with maximum component error:
  T 4.85e-7, Q 1.80e-7 (up to quaternion sign), S 3.58e-7.
  **79** sign-negated but rotationally equivalent quaternions were seen.
- Reconstructed helper transforms and compressed ICE animated joint
  tracks are **not** independently verified by this skeleton check.

## Actual asset changes

1. `characters/abby/animations/mm-explore.ycd`: removed top-level PAK
   origin and per-clip source URLs/offsets/codec origin identifiers for
   **259** clip metadata entries. The complete original *compressed animation
   body*, clip names, stable IDs, skeleton dependencies and frame timing
   are unchanged, verified by body SHA-256.
2. `characters/abby/animations/fall-medium.ycd`: removed original
   animation bank, original retarget source URI and old importer labels.
   Retargeted skeletal sample bytes and stable animation IDs are intact.
3. `characters/abby/animations/traversal.ycd` and
   `characters/abby/models/abby.ymt`: replaced absolute previous-developer
   logical paths with NorthStar VFS paths. Underlying compressed asset
   bodies are bit-identical.
4. New private-to-neutral cook pipeline:
   `tools/dev/cook_abby_northstar_channel_cache.py` emits **1,647**
   sanitized `NEF8/YCD v4` source-channel cache files under
   `out/northstar_import/characters/abby/animations/channel_cache`.
   Filenames use semantic engine categories
   (`locomotion_explore`, `climbing_ladder`, `interaction_door`,
   `facial`, `crafting_bench_*`) and neutral per-group sequence numbers.
   The bytes of the original compressed source channel payload are retained
   exactly; no source archive names or game references appear in the metadata.
   These files are **NOT playable YCD v3**, and are not installed into
   production `sharedAssets` until complete skeleton mapping exists.

Private provenance manifests:

- `out/tlou2_native/abby_original/mm_explore_runtime_provenance.json`
- `out/tlou2_native/abby_original/runtime_asset_provenance/`
- `out/tlou2_native/abby_original/northstar_channel_cook_provenance.json`
- `out/tlou2_native/abby_original/abby_primary_skeleton_parity.json`

All provenance stays outside shipping game assets. Independent original
identity audit after namespace normalization remains **257/259** clips
matching names/frame-rate/frame-count and **255** matching original source
offset references via private provenance.

## Enforcement and commands

```powershell
python tools/dev/verify_abby_primary_skeleton.py
python tools/dev/audit_abby_ice_source_parity.py
python tools/dev/normalize_abby_animation_assets.py
python tools/dev/normalize_abby_resource_metadata.py
python tools/dev/cook_abby_northstar_channel_cache.py
python tests/abby_neutral_asset_cook_smoke.py
python tools/dev/audit_abby_playable_ycd_integrity.py
```

Additional native YCD binary audit: **PASS**, three gameplay animation
dictionaries containing **261** clips in total (`mm-explore`,
`fall-medium`, `traversal`), with valid sampled Q/T/S,
referenced joint indices and a sampled maximum quaternion norm
error of **4.13e-8**. Output:
`out/northstar_import/characters/abby/animations/playable_ycd_qa.json`.
This is an integrity and ABI test, **not** proof that each clip's
motion matches the original compressed ICE source.

V8 + Vulkan Player runtime checks performed after namespace migration:
Abby movement and 180-degree turn **PASS**; basic unarmed Player and
world weapon pickup **PASS**. The ragdoll/get-up lifecycle passed in
a serial run, though a concurrent E2E run failed to recover, so
simultaneous-process stability remains unaccepted.

`tools/build_dist.py --qa-only` invokes the same Abby metadata
namespace scan before packaging. It rejects origin strings or absolute
developer paths discovered in NEF8 metadata and loose resources.

QA validates all **1,647** cooked files, their hashes, unchanged compressed
channel payloads, runtime namespace cleanliness, stable animation dictionary
metadata and negative-control detection of deliberately injected references.
No existing `sharedAssets` version is overwritten with unmapped YCD v4.

## Remaining engineering work

- Recover all compressed ICE v6 body keyframes. Current decoder covers
  only verified auxiliary RAWCHANNELS, and must **not** infer a hashed
  channel-to-YMT mapping from approximate pose similarity.
- Confirm helper binding transforms and full animation Q/T/S against
  independent ground truth before creating additional playable YCD v3.
- Build a stable NorthStar semantic clip alias/retarget map for graph
  transitions and author foot-contact markers for all gait phases.
- Physical foot-plant quality remains **NOT_ACCEPTED** (prior multi-run
  grounded duty ~9.7% and heel/toe p95 >0.16 m); this transfer work
  does not claim to fix Jolt foot sliding.
- Full Player lifecycle E2E should be assessed serially and repeatedly:
  one concurrent test missed recovery while a later isolated run passed.
  Production stability cannot be inferred from one isolated success.

No commit, push, public distribution or production dist replacement performed.

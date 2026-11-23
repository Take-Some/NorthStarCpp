# Original ICE/RAWCHANNELS → NorthStar YCD: verified status

## Generated source-channel YCD files

Command:

```powershell
python -m tools.native_rawchannels_to_ycd
python -m tests.test_native_rawchannels_to_ycd -v
python -m tools.dev.verify_native_rawchannel_roundtrip
python -m tools.dev.verify_native_skeleton_bindings
```

Outputs (private; original game data; never committed into sharedAssets):

| Original source | File | Frames | Decoded source TRS channels |
| --- | --- | ---: | ---: |
| Ellie explore idle | `out/tlou2_native/staged_ycd/ellie/idle.ycd` | 301 | 4 |
| Ellie explore walk | `out/tlou2_native/staged_ycd/ellie/walk.ycd` | 124 | 4 |
| Ellie explore run | `out/tlou2_native/staged_ycd/ellie/run.ycd` | 71 | 4 |
| Ellie explore sprint | `out/tlou2_native/staged_ycd/ellie/sprint.ycd` | 126 | 4 |
| Isaac-associated cinematic | `out/tlou2_native/staged_ycd/isaac_scene/torture_idle.ycd` | 81 | 8 |

The YCD *source-channel* container is NEF8 kind 11, binary dictionary **v4**.
It preserves the original PAK's 64-bit channel hashes and the frame-major
TRS samples as float32 values. Source f16 values promote to float32 exactly.
The metadata records the verified source ICE/PAK SHA-256, the original
channel encoding, and the unsupported source-channel hashes. Test playback
is prohibited: `playable=false`, `joint_binding=unverified`.

## Bulk source-channel YCD library

Run:

```powershell
python -m tools.dev.batch_original_rawchannels_ycd
python -m tests.test_original_source_ycd_library -v
```

The six extracted original PAK banks now produce **1,639** staged YCD v4
files containing **9,225** preserved original channel hashes and **661,805**
source TRS samples. Total output: **11,953,031 bytes**. Sixteen original
clips lacked any decodable raw channels, and twelve ANIM source entries
were rejected during decoding.

Source archives: `out/tlou2_native/staged_ycd/library/`. The library's
`manifest.json` records the exact original names, ICE SHA-256, YCD
SHA-256, frame count and TRS track count. Every staged YCD passes an
authenticated NEF8 readback test against that manifest. **No library
file is a playable skeletal animation.**

## Distinction from playable animation

NorthStar Player's existing skeletal clip loader accepts **YCD v2/v3**
and interprets the track IDs as **YMT bone indices**. It does **not** accept
this v4 variant, deliberately: the original RAWCHANNELS are identified by
opaque 64-bit channel hashes, not validated YMT joint IDs, and may be
motion-matching targets rather than skeleton-local bone transforms.
Converting these tracks to v3 by assigning arbitrary bone indices would
fabricate wrong character poses.

## Original rig audit

`tools/dev/verify_native_skeleton_bindings.py` established, against
original Naughty Dog JOINT_HIERARCHY PAK:

- Ellie: 1,074 YMT joints; **520** primary authored joints verified.
- Isaac: 757 YMT joints; **430** primary authored joints verified.
- Maximum original-vs-YMT bind component error: < 5e-10.
- Ellie helper binds: 51 primary aliases and 503 identity-filled.
- Isaac helper binds: 51 primary aliases and 276 identity-filled.

The helper transforms are derived during an earlier extraction and are
**not independently proven exact**.

## Remaining blockers for matching the original

1. The full ICE 6/7 compressed body track decompressor (and remaining source
   encodings, including bit-packed tracks) must recover original per-frame
   skeletal TRS rather than only auxiliary RAWCHANNELS.
2. Source compressed track IDs must be mapped to verified original YMT
   joint indices (including roots/helpers). Motion Matching and root motion
   must be reproduced appropriately.
3. All output body tracks must pass independent frame-by-frame comparison.
4. Only then may a complete, playable NEF8/YCD **v3** replace the 16
   procedural clips per character in `sharedAssets`.

The staged v4 files ARE native binary YCD archives containing unmodified
source-derived motion samples, but ARE NOT full-body playable animations.
No procedural/Abby-retargeted clips were presented as original.

## Further recovered Isaac cinematic source assets

Searching the original seq-fob-isaacs-refusal=010..070.pak scene archives
revealed 18 ANIM references specifically prefixed isaac= (six parts, three
records each). Six one-frame chunk-last resources containing 38 verified
RAWCHANNELS are now stored in source-channel YCD v4 under
out/tlou2_native/staged_ycd/isaac_actor/. Their full cinematic poses are
not reconstructed; the other 12 actor references need STM decoding.

An independent scan of six original ANIMMAGICSTR streams identified 2,950
original ICE blocks (67,631,024 bytes, codec 1 or 6), with no rejected
candidate signatures. All offsets, lengths, hashes and ICE headers were
verified. The blocks belong to multi-actor cinematic files. A subsequent original
STM per-page resource-table decoder has now verified exact actor ownership
of every page and extracted the 272 ICE v6 pages explicitly named "isaac=".
The older signature-only index remains a source overview, not the
authoritative actor mapping.

Commands:

    python -m tools.dev.extract_confirmed_isaac_cinematic_channels
    python -m tests.test_confirmed_isaac_cinematic_source -v
    python -m tools.dev.index_isaac_cinematic_ice_streams
    python -m tests.test_isaac_cinematic_stream_index -v

## Transfer readiness

All 1,639 original source-derived YCD v4 files pass an end-to-end original
PAK comparison for 9,225 channels and 661,805 samples. Total original
bytes re-encoded and compared: 9,181,778 (no discrepancies). The six PAK
banks contain 1,667 ANIM entries; the remaining 28 are explicitly listed
with rejection reasons in the library manifest.

    python -m tools.dev.verify_original_ycd_library_against_paks
    python -m tools.dev.original_animation_transfer_acceptance
    python -m tools.dev.original_animation_transfer_acceptance --strict

The final strict command is designed to exit 2 until ALL original full-body
ICE transforms and source-to-YMT bone assignments have been independently
verified. Current verified playable original YCD v3 coverage remains 0/32
required character roles. The staged v4 archives must never be installed as
playable animation clips.

## Source-exact original Isaac ICE from ANIMMAGICSTR pages

New decoder: `tools/dev/extract_isaac_original_stm_ice.py`.
Each original STM is a sequence of embedded PAK-like resource pages, not
just a raw compressed stream. The page directory contains a source ANIM
entry with exact actor name, native actor ID and a page-relative reference
to a compressed ICE record. Every page is authenticated against the original
STM and every ICE payload is copied byte-for-byte with SHA-256.

```powershell
python -m tools.dev.extract_isaac_original_stm_ice --extract
python -m tests.test_verified_isaac_actor_ice -v
```

All six segments contain **2,950** typed ANIM pages. **272** have native
actor names starting with `isaac=` and share the original actor ID
`0x0E639A08`. These are all ICE codec **6**, totalling **20,534,800**
verified bytes, extracted to
`out/tlou2_native/isaac_original_ice/segment_XXX/isaac_chunk_XXXX.iceanim`.
Exact source page offsets, scene segment, chunk ordinals, original STM
SHA-256, ICE SHA-256 and frame counts are preserved in `manifest.json`.
The original actor hash 0x0E639A08 also matches the same actor ID in the
`JOINT_HIERARCHY` record of `isaac-skel.pak` (757 joints). This establishes
source actor-to-skeleton identity independently of scene filenames, but does
not decode per-bone ICE transforms.

Segment counts: 010=86, 020=34, 030=41, 040=31, 050=46, 060=34.
The tests re-read every original STM and compare all 272 extracted
ICE byte buffers to their authenticated actor-qualified page records.

**Important distinction:** This resolves actor ownership of the
compressed ICE clips. It does NOT decode the skeletal keyframes or
bind those decoded tracks to Isaac's 757-joint YMT skeleton. The
original compressed source ICE is not a Player-readable YCD v3.

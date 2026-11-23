# Character asset namespace conventions

NorthStarCpp character bundles use a stable VFS namespace: characters/<id>/.
Names are ASCII letters, digits, underscores and hyphens (maximum 72 chars).

## Recommended layout

    characters/
      abby/
        abby.character.json
        models/
          abby.ydd
          abby.ymt
        materials/
          abby.ymat
        textures/
          abby.ytd
        animations/
          mm-explore.ycd
          traversal.ycd
          fall-medium.ycd

## Ellie (staged)

`characters/ellie/ellie.character.json` and `prefabs/characters/ellie.nprefab`
are registered for engine-wide reuse. The direct Python PAK importer now
extracts real Ellie native YDD geometry previews (15 independent part files,
47 submeshes with original twelve-source-influence streams), a partially
reconstructed 1074-joint YMT, a native 397-texture YTD, and native 42-material
XML YMAT. Original PAK, GPU and ICE animation buffers are retained locally
in `Shared/Source/NorthStarCpp/characters/ellie/` (outside the runtime VFS and Git).

The existing C++ NVRM parser can resolve the canonical shared YMAT and load
source skin influences into the eight-weight CPU skinning path. Full linking,
GPU skinning, the remaining 503 helper bind transforms, original ICE-to-YCD
conversion, and viewport validation remain incomplete. The regular
`ellie.nprefab` is **not** ready: it still targets the future `ellie.ydd`.
Use `prefabs/characters/ellie_preview.nprefab` for geometry inspection.
QA: `python tests/ellie_native_extraction_smoke.py` and
`python tests/ellie_native_material_skin_smoke.py`.
Full report: `characters/ellie/README.md`.

The character descriptor uses schema northstar.character.v1. It lists the
model, skeleton, appearance material and texture dictionary, and named
animation clip references. Each character has its own resources; no fake
stand-in texture packs are created.

The Qt Content Browser categorizes *.character.json as Character, includes
a Characters category filter, and displays the source paths and animation
count in the asset Inspector. Gameplay code selects which character to use
through project-specific configuration (e.g. playerConfig.js).

## Imported source references

Original binary YDD/YMAT files remain byte-for-byte unchanged. Some imported
YDDs refer to materials/character_<id>.ymat@entry, while imported YMATs refer
to textures/characters/<id>.ytd@entry. For a matching canonical source path,
the native C++ loader maps these refs to
characters/<id>/materials/<id>.ymat@entry and
characters/<id>/textures/<id>.ytd@entry.

Only the matching source convention is remapped, with strict ID validation.
Unrelated or unsafe paths remain unchanged. No plugin C ABI changes.

## Migration and validation

    python tools/migrate_character_assets.py
    python tools/migrate_character_assets.py --apply
    python tools/migrate_character_assets.py --verify
    python tools/migrate_character_assets.py --finalize

The utility checks SHA-256 of seven known imported resources. If a file is
locked by a running Windows process, the migration can stage a verified copy
and retain an identical legacy alias until it can be removed safely.
It never kills Player or Editor processes.

Regression gates:
- northstarcpp_asset_catalog
- northstarcpp_character_namespace_rebase
- northstarcpp_skeletal_asset_interop
- northstarcpp_material_resources
- northstarcpp_editor_asset_pipeline


## Modular outfit skinning and secondary-motion safety (2026-11-23)

All interchangeable `Head`, `Hair`, `UpperBody`, `LowerBody`,
`Footwear` and `Accessories` sections must reference the compatible
native skeleton and bind basis. The engine's `CharacterAppearanceRegistry`
preserves each section's original eight bone weights when composing YDDs.

**Primary motion always wins:** YCD/YMT skinning defines the authoritative
pose every frame. `CharacterSecondaryMotion` first transports each cloth/
hair particle by its corresponding newly skinned vertex delta, and only then
solves secondary forces and constraints. This prevents trailing cloth and
apparent detachment when the NPC walks or runs. The CPU solver additionally
projects inward secondary displacements back toward the animated outward
surface (3 mm tolerance). It is not full cloth-body triangle collision.

Fully covered original naked-body sections named `upper_skin_*` are
excluded from an opaque `UpperBody` composite. Model authors must expose
deliberate bare-skin regions explicitly via an approved outfit/visibility
profile; do not add complete naked-body fragments beneath opaque garments.

Regression tests:

- `northstarcpp_character_secondary_motion`: 160 animated skin frames,
  100 outward-contact frames, wind/gravity, teleports and original UVs
- `northstarcpp_character_appearance`: real source YDD/YMT, PBR section
  resolution, shared skeletons, no duplicate concealed body sections
- `northstarcpp_living_roads_female_*_gpu`: four D3D12 captured source
  NPCs with original YCD idle/walk/run, composited accessories
- `northstarcpp_living_roads_garment_*_gpu`: individual upper-body
  authoring/quality gates; not all imported source garments are approved

### Animated-body collision and cloth self-contacts

`character_animated_body_capsules()` generates up to fourteen anatomical
capsules from the current **post-IK YCD/YMT bone palette** using original
inverse bind matrices and `mesh_to_skeleton`. Colliders cover torso, neck,
head, upper/lower arms and legs. The CPU secondary solver pushes mobile
cloth/hair vertices out of those capsules **after** the ordinary pose
envelope clamp, so that clamp cannot undo collision responses. Primary
skeleton-pinned vertices do not move.

The self-contact phase uses a 3D spatial hash and a default budget of
6,000 sampled cloth vertices per simulated NPC. It excludes shared
triangle-edge neighbors and vertices already close in the **rest pose**,
preventing seam inflation and protecting source-authored multi-layer
garment surfaces. The runtime retains its 8-nearby-NPC CPU simulation
budget; distant NPCs continue GPU skinning.

CPU tests now include 40 frames with 5,355 synthetic moving-body contacts,
non-adjacent cloth-to-cloth contacts, 160 skinned-pose-follow frames,
and assertions that the actual 71-joint NorthStar humanoid generates
at least ten valid anatomical capsules. A default `Vector3{0,0,0}`
fix prevents accidental resets from an uninitialized `world_motion`
value. `NORTHSTARCPP_DISABLE_SECONDARY_MOTION=1` disables this stage
for a matching A/B render test; set
`NORTHSTARCPP_FORCE_CPU_SKIN=1` as well to preserve the same skinning
backend when comparing baseline and collision-enabled frames.

**Remaining production limitations:** capsules are bone-derived proxies,
not a closed triangle-level body SDF; sparse self-contact covers only
sampled vertices and does not guarantee absence of triangle/triangle
intersections. Physically thick jackets need authored collision radii,
material thickness, cloth pin weights and a clothing coverage/occlusion
mask. Manual high-resolution close-up UV/seam and cloth collision
acceptance is required on all moving outfits. `formal_vest` and
`lab_shirt` remain experimental until their source underlayers and
coverage are recovered. Original game installations remain untouched.


### Cloth contact QA and known outfit fitting defects

The capsule contact now respects the **authored animated skin distance**
when a coarse bone capsule extends beyond the original mesh. This is a
relative non-penetration constraint, not an instruction to push garments
to the proxy capsule's estimated radius. It visibly reduces overspread
collars and sleeves caused by coarse capsule overestimation.

A controlled capture matrix is retained at
`out/qa/cp77_real_variants/cloth_contact_ab/collision_acceptance.json`.
It contains real GPU PPM screenshots for the corporate and casual models,
with pre-fitted collision, pose-fitted collision and fully disabled
secondary simulation, each in idle/walk/run/evening conditions. Capture
timing can change the sampled YCD phase; do not interpret raw pixel
differences as pure solver displacement. Source garment/skin gaps remain
visible even with secondary physics disabled, especially the waist of
the casual top; shoulder/coat artifacts still need original RED4 outfit
coverage reconstruction, explicit cloth pin maps, seam-aware collision
proxies and manual GPU approval.

The main Player executable can be locked by an active Editor/Player
session. The separately linked and natively smoke-tested build
`out/build/northstarcpp_player_cloth_collision.exe` is available for
testing without replacing the running executable.


### RED4 HQL source body and explicit garment coverage (2026-11-23)

Native source skin for extra garments is now extracted from
`base/characters/common/base_bodies/woman_average/t0_000_wa_base__full_hql.mesh`
in the **locally installed original game**. Its 11 source meshes and 172
source joints are validated against the canonical NorthStar 71-joint YMT.
The importer preserves source vertex positions, UV, normals and up to 8
skin weights while mapping shared joints to the canonical rig.

**Critical source correction:** the previously used
`legacy_body_underlay()` reader names several sections of
`female_body_base.ydd` as torso/arm skin although those source YDD
material slots say `jacket` or `pants`. Those material labels make them
unsuitable as an authoritative original bare-skin source. Importing
`t0_000_wa_base__full_hql.mesh` directly avoids this ambiguity. The
garment pipeline now refuses unproven bare-skin geometry.

The `tools/qa/character_garment_fit.py` authored coverage rules select
the original body triangles explicitly. `casual_tank` exposes only the
source waist/stomach, high hips, upper arms/shoulders and forearms;
covered chest, back and lower body triangles are not cooked. The
`formal_vest` retains a source-backed business shirt solely in exposed
sleeves, collar and visible V region. That shirt is a rigid YCD-skinned
underlayer, **not** a second cloth simulation layer. It references the
existing `female_corporate_01` YMAT material `shirt_business_0`, avoiding
a new/unstable local material identifier. Local YMAT member order (including
the still-referenceable `skin_body` member) is preserved exactly.

The original source body hash and the authored fit profile are recorded
in every `characters/garments/<style>/garment.json`. The public
`Character.appearance` compositor accepts explicitly named
`upper_exposed_skin_*` sections, while rejecting concealed
`upper_skin_*` sections. Clothing remains interchangeable with the
existing six slots and 71-joint animation pipeline.

Hardware acceptance evidence:
`out/qa/cp77_real_variants/body_hql_coverage_acceptance.json`
includes PPM paths for all four real extra garments, original idle/walk/
run clips, four turned yaw angles and five near-camera close-ups per
garment (52 captures). Native appearance/physics CTests and Living Roads
with 12 NPCs pass. These automated GPU checks establish correct resource
loading and dynamic rendering; they **do not** establish full source
appearance parity or the absence of every triangle-level intersection.

`formal_vest` and `lab_shirt` remain in the **experimental** catalog
and are not used by the active NPC population. Full RED4 MLMask,
microblend, worn-surface parity, per-outfit authored collision volumes,
and exhaustive manual seam inspection remain separate release gates.
Original game files are read-only; no original assets are redistributed.

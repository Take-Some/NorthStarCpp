# First Person Platform — pistol/arms ADS visibility (2026-11-19)

## Problem

The First Person Platform project uses Abby's complete skinned rig and
a full-size pistol attached to the animated `r_hand_prop_attachment`.
In first-person aim-down-sights (ADS), the hands and pistol could leave
the frame or appear occluded by the owner's head/torso.

Root cause verified with the real Abby YDD/YCD and WeaponLab XML:
`SkeletalSceneFrame::attachment_transform()` independently applied
body-collision displacement after the two-hand IK solve. At pitch -1.10 radians
the weapon's rear sight was displaced approximately 0.18–0.19 m from the
camera ray while the right-hand IK wrist matched its target.

## Corrections

1. **One transform for hands and weapon:** Remove the post-IK body-collision
   translation of camera-forward weapon attachments. The gun is no longer
   moved separately from its real grip socket.
2. **Camera-space ADS render reframe:** `ads_viewmodel_reframe` computes a
   bounded optical-ray correction (maximum 0.40 m). In the viewport the
   correction translates the *existing* skinned actor mesh and republishes
   its socket transforms together. It does not move the gameplay Pawn,
   collision capsule, scripted camera, or ballistic hit origin.
3. **No owner-body occlusion in ADS:** A first-person full-body visual uses
   the same native skin's arm/hand triangles during ADS; the head and chest
   are not submitted in the local FPS frame. Hip-fire and third-person body
   rendering remain unchanged. There is no replacement low-resolution gun.
4. **Clipping:** For a local first-person visual, the render camera near plane
   is limited to 0.02 m without modifying the physics camera or the original
   camera world position.
5. **Extreme downward pitch:** While ADS torso geometry is excluded from
   view, the IK wrist targets do not receive a conflicting body-clearance
   push at pitch below -0.78 radians. Both hands still use the canonical
   skeleton bones and grip/attachment sockets.

## Acceptance / regression

- `northstarcpp_camera_owner_clearance`: **PASS** — first-person camera
  remains clear of the player capsule, and viewmodel near-plane policy is
  validated.
- `northstarcpp_viewport_pistol_ads`: **PASS** — real Abby YDD/YCD and
  `weapon_grips.xml`, yaw/pitch sweeps, recoil, iron-sight alignment, two-hand
  grip, left/right arm separation, first-person arm-only rendering policy,
  mirrored skeleton mapping. At very steep ±1.25 rad pitch, camera alignment
  is subject to the test's 0.012 m optical tolerance, versus 0.005 m during
  normal ADS.
- `cmake --build out/build --target northstarcpp_player`: **PASS**.
- Player check-scene with `Projects/NorthStarFirstPersonPlatform/main.nscn`
  and D3D12 WARP: **READY**, zero engine startup failures.

## Follow-up investigation after player reported disappearing pistol (2026-11-19)

The earlier geometric tests were not exercising the *actual* First Person
Platform equipment-to-visual-mode transition. The project installs a
`Factory.weapon({holder: ...})` controller, but `PlayerCharacterVisual`
checked only `Player.inventory.weapons.equipped`. A Factory controller
does not automatically populate the persistent inventory: the visual
could remain `armed=false` and fail to set `ads=true` despite the pistol
being equipped.

The shipped modular `api/weapon/weapon.js` and monolithic
`api/northstar/bootstrap.js` now expose
`WeaponController.activePlayer`, set only while a player-driven
controller owns a live equipped prefab, and clear it at stop. Both
versions of `PlayerCharacterVisual` now read this state in addition to
`Player.inventory.weapons.equipped`. This changes the *real ADS mode
selection*, not only the C++ sight-pose calculation.

`tests/weapon_ads_visual_controller_smoke.js` runs the real modular SDK
classes under Node and verifies a Factory controller's default
`playerDriven` mode with a holder, independent of Inventory, plus ADS
press/release/re-press and weapon disposal. The test is registered with
CTest when Node is installed.

The project `run.cmd` and `verify.cmd` used a missing legacy Player at
`../cache/qt-pie-icons-build` and an absent repository-root
`sharedAssets/` directory. They now default to
`out/build/northstarcpp_player.exe` and the actual engine source
`engine/northstarcpp/resources/sharedAssets`.

Additionally, `create_fps_menu()` no longer mounts runtime NSPs twice
when `mount_project_assets()` already mounts them. The duplicate
mount previously aborted `fps.ui_asset` during `verify.cmd`.

Validation: 3/3 targeted CTest tests pass; `verify.cmd` completed its
WARP check-scene and runtime-init smoke phases with `READY` and a
logged `Equipped Pistol`. The original Abby YDD arm-mask path yields
13,323 selected vertices and 22,702 complete arm triangles at the
existing 0.975 threshold.

One subsequent whole-player rebuild attempt was blocked because the
currently open Qt Editor holds `physics_jolt.dll`; it was not forcibly
closed. A previous complete build and successful `verify.cmd` are
confirmed, but the very latest SDK diagnostic logging has not been
relinked into that executable while the DLL remains locked.

## Remaining validation

These tests validate scene startup, geometry/IK policies and compiled code;
they do **not** prove frame-by-frame visibility of every skinned vertex in
a continuously running manual ADS transition. A final on-screen visual
walkthrough with ADS press/release, pitch sweeps, recoil and moving/turning
is required. Vulkan/D3D12 image parity, GPU-readback screenshots and
frame-time impact remain to be measured. Other pre-existing material
asset warnings in the scene are unrelated to ADS.


## Global intermittent disappearance fix (2026-11-19)

Three independent causes were repaired in the shared engine viewport:

1. The common ADS camera-space correction function returned an empty
   Vector3 on a no-op/invalid input. Math float3() does not initialize
   components in Release. A real native smoke reproduced an infinite
   sight error. All rejection/no-op branches now explicitly return
   (0.0, 0.0, 0.0).
2. A bone-attached gun was eligible for distance and streaming culling
   based on its old world-spawn position, before the rig socket
   transformed it into the hand. The viewport now uses the animated
   parent as the culling anchor and skips obsolete child-cell eviction.
3. When YCD/Animation Graph updates failed transiently, retained
   animated mesh geometry was submitted without its hand sockets.
   The retained-pose path now republishes sockets, and a one-frame
   previous-socket fallback prevents visible flicker.

Regression: 1024 repeated zero-correction checks, stale-spawn-to-parent
anchoring, one-frame fallback and recovery, actual imported Abby
YDD/YCD ADS/recoil/yaw/pitch checks. All pass. Five relevant CTest
cases pass: viewport_pistol_ads, viewport_frame_builder,
camera_owner_clearance, fps_weapon_effects and project_gameplay_scripts.

Native Vulkan Player was READY and rendered the attached pistol during
programmatic ADS on/off cycling. Logs confirmed 15535 pistol vertices,
21902 triangles and 11282 in-frustum vertices on the sampled ADS frame.
Both out/build/northstarcpp_player.exe and
out/build/northstarcpp_editor_qt.exe compiled successfully.
The out/q7 rebuild is incomplete and production dist is untouched.
Pixel-by-pixel GPU acceptance against every environment occluder is
not yet verified.

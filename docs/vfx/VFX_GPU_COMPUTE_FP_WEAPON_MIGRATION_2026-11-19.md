# NorthStarCpp — Engine.VFX / GPU Compute / FP Weapon Migration

Date: 2026-11-19. Repository: NorthStarCpp, working tree only.
Release classification: **development / GPU compute QA**. Not production-complete.

## Implemented gameplay and visual domains

- `vfx_decal_manager.hpp`: world-persistent, bounded decals with stable
  handles, finite lifetime/opacity, FIFO eviction, and optional rigid-body
  entity-local transforms. `fps_weapon_effects.cpp` now admits hit decals
  independently of short-lived sparks and smoke. Viewport uses bounded
  triangle projection against existing material geometry; nine Materials V2
  sprite batches include weapon effects, flames, rain and snow.
- `vfx_domain_systems.hpp`: independent deterministic Explosion, Fire,
  Weather and particle-domain managers. Event/cosmetic only: no damage,
  extra collision, persistent fire gameplay, or artificial entities.
- Public V8 `Engine.VFX` with `explosions`, `fire`, `weather`,
  `decals` and `particles.stats()`. TypeScript contracts and Node
  smoke verify validation, handles and provider unavailability.
- Native `FpsWeaponEffects` merges domain visuals using a bounded CPU
  particle fallback. This is **not** GPU-authoritative runtime rendering.

## Actual GPU compute QA on installed adapters

The new standalone kernels both implement one GPU particle-state layout:

```
float4 position_age;   // xyz world position, w elapsed seconds
float4 velocity_drag;  // xyz velocity, w drag/s
float4 params;         // lifetime, gravity, size, kind
sizeof(ParticleState) = 48 bytes
```

- Vulkan: `modules/render/shared/vfx_particles_compute.comp`.
  Built to SPIR-V using `glslangValidator`; standalone Vulkan queue,
  SSBO, descriptor set, compute pipeline, synchronization and readback.
- D3D12: `modules/render/shared/vfx_particles_compute.hlsl`.
  Compiled to `cs_5_0` with `D3DCompile`; standalone UAV, root signature,
  compute pipeline, barriers, fence and readback.
- Both tests issue **60 actual GPU Dispatch operations for 8192 particles**,
  compare CPU reference x/y/age and enforce expiry beyond one workgroup.
  Vulkan tested on **NVIDIA Quadro RTX 4000**; D3D12 selected hardware.
- CTest cases: `northstarcpp_vfx_gpu_vulkan`,
  `northstarcpp_vfx_gpu_d3d12`: both **PASS** in the development build.

**Do not confuse this with completed production GPU particles.** The shaders
currently execute in standalone GPU QA, not in the Vulkan/D3D12 frame graph
of the Player renderer. Scene VFX continues to use CPU particles and Material
V2 visual batches. Renderer-owned SSBO lifetime, GPU event enqueue/compaction,
indirect/instanced draw, resource barriers against render passes, transparent
sorting and CPU/GPU frame-time regression are still outstanding.

## First Person Platform migrated

- Scene V3 NEF8 contains one new authored skeletal child
  `SkeletalMesh` under Pawn, stable entity id **42**; the 41 existing
  entities were preserved.
- `assets/scripts/main.js` uses the engine `WeaponController`, not
  a second project-local `PistolWeapon`. `PlayerCharacterVisual` is
  shared by AbbyPistolDemo and FP Platform from SDK
  `api/character/player_visual.js`.
- Original scripts/scene are saved in
  `Projects/NorthStarFirstPersonPlatform/migration/legacy-script-backups/`.
  The migration utility verifies an existing migration on subsequent runs.
- Shared real YDD pistol profile retains
  `muzzleLocal = (0, 0.0738, 0.238)`. After inspecting the original
  `models/weapon/pistol/pistol.ydd`, corrected
  `ejectionLocal = (0.011, 0.085, 0.095)` from the earlier incorrectly
  displaced `(0.047, 0.064, 0.035)`. Current nearest slide vertex
  distance is about **0.002 m**; the old coordinate was about **0.031 m**.
  Sighting/muzzle mesh bounds and three identical configurations validated
  by `tests/inspect_pistol_ejection_port.py` (**PASS**).
- These data prove **local mesh geometry**; GPU animated world-space pose,
  ADS alignment, left-hand grip and visible shell trajectory remain
  unaccepted until a reliable in-scene GPU capture succeeds.

## Validation and reproducibility

```powershell
cmake --build out/build --target northstarcpp_vfx_gpu_vulkan_smoke northstarcpp_vfx_gpu_d3d12_smoke -j 4
ctest --test-dir out/build -R "northstarcpp_vfx_gpu_" --output-on-failure
python tests/inspect_pistol_ejection_port.py
node tests/engine_vfx_api_smoke.cjs
node tests/gameplay_scripts_smoke.cjs
node tests/weapon_ballistics_shared_smoke.cjs
```

Additional module-level VFX tests, including projection, decals, flash
lighting, and domain systems, were **6/6 PASS**. The shared Weapon API
and FPS gameplay JS regressions also passed; the weapon-ballistics JS test
was aligned to the currently grouped `engine.*` API contract and passed.

Runtime blocker: both the existing ADS alignment script
`tests/weapon_live_ads_alignment.py` and the newly added native
`tests/weapon_live_fp_socket_pose.py` timed out at the beginning of
`logger.initialize` in copied standalone Player runs (WARP and hardware).
Neither reached a gameplay frame or produced a valid socket marker.
The `--runtime-init-smoke` mode skips the normal logger provider setup,
so its READY result does not contradict this failure. Standalone logger
provider tests pass, but the full Player logger initialization remains
unresolved. Do not treat static YDD geometry as animated socket/GPU-frame
acceptance.
The final Player startup and smoke tests must be checked separately from
this failure mode.

## Production blockers (explicit)

1. Integrate the GPU compute SSBO into runtime **both renderer providers**
   and render particles directly from that GPU-resident state; add async
   compaction, sorting and adaptive budgets without CPU readback stalls.
2. Retain projected decals across scene streaming and rigid-body moves;
   connect actual hit entity stable IDs and per-frame poses, and implement
   deforming skinned-bone decal attachment or deferred GBuffer decals.
3. Add configurable VFX/collision/graphics provider extensions and move
   scene VFX out of the weapon-specific ownership bridge.
4. Visual acceptance of FPS handgun muzzle, sight picture, ejection point,
   left-hand grip and animated bone transforms on real YMT/YCD and GPU frames,
   for both D3D12 and Vulkan, including traces and GPU readback.
5. GPU p95/p99, memory and feature-parity tests in Night City and FPS
   Platform; clean-install dist acceptance.

Do not replace `dist`, delete other working files or publish a release on the
basis of standalone compute tests. No commit/push in this work.

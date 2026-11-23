# NorthStarCpp — VFX reference audit / weapon particles (2026-11-18)

Scope: review of user-supplied `vfx(2).zip` (201 ZIP entries) and working-tree NorthStarCpp implementation.
No reference source code was copied into the engine. This report distinguishes implementation from verified runtime parity.

## Reference structure

The archive includes independent, substantial subsystems:

| Reference modules | Responsibilities (architectural categories) | Current NorthStarCpp approach |
| --- | --- | --- |
| `vfx/systems/VfxWeapon.cpp`, `VfxProjectile.cpp` | Gunshot, muzzle and projectile events | Ballistics plus short-lived weapon FX |
| `vfx/particles/PtFxManager.cpp` | CPU particle lifecycle and emitters | Bounded analytic particle events |
| `vfx/gpuparticles/PtFxGPUManager.cpp` | GPU particle management | Material-V2 alpha sprites, not general GPU simulation |
| `vfx/decals/DecalManager.cpp` | Surface decals | Temporary surface-oriented mark, not persistent projected decals |
| `vfx/systems/VfxExplosion.cpp`, `VfxBlood.cpp`, `VfxWeather.cpp` | Domain-specific VFX | Not ported; separate workstreams |

Archive filenames and component inventory are evidence of structure, **not** a guarantee of runtime parity, matching assets, or identical rendered results.

## Root causes / implementation gaps found

- Runtime had only three visual categories (flash, spark and smoke).
- Native script capability `engine.weaponfx.effects.emitShot` accepted only a muzzle.
- The canonical `WeaponBallistics.solve()` returned one authoritative muzzle ray and hit, but `WeaponEffects.fire()` did not consume it for impact or tracer visuals.
- Previous shot FX mixed procedural muzzle animations and persistent Jolt brass correctly. Avoiding duplicated physical shells remains mandatory.
- Per-provider D3D12/D3D11/Vulkan Materials V2 already supports translucent sprites; no new renderer ABI was needed.
- Non-V2 renderer fallback still uses coarse cubes; that is not production visual parity.
- The NorthStarFirstPersonPlatform sample uses a legacy training pistol without calibrated muzzle and ejection sockets. Do not forge a camera-origin muzzle to force a fake flash.

## Worktree changes

1. **Generalized short-lived weapon events** in
   `modules/api/include/northstarcpp/fps_weapon_effects.hpp` and
   `modules/host/fps_weapon_effects.cpp`:
   `emit_at` (existing flash),
   `emit_tracer` (optical streak along a resolved ballistic ray),
   `emit_impact` (material-aware dust, sparks, short surface mark).
   The new surface enum is unknown, metal, concrete, wood, soil, glass, organic.
   Events are deterministic and bounded by `VfxBudget` and do not allocate physics objects.
2. **Six translucent sprite kinds** in
   `modules/viewport/viewport_weapon_fx_sprites.hpp` plus frame scratch:
   flash, spark, smoke, dust, tracer and surface mark. Hit marks use supplied
   contact normals instead of camera-facing billboards. Atlas batches remain
   prewarmed for provider shader stability. The six-atlas RGBA buffer (~1.3 MiB)
   is now allocated on the heap exactly once, avoiding overflow of the default
   Windows render-thread stack. Existing muzzle/shell behavior retained.
3. **Script routing and SDK**:
   `window_script_bindings_host.cpp` supplies
   `engine.weaponfx.effects.emitImpact` and `emitTracer`;
   `script_api_hierarchy.hpp` routes the canonical
   `engine.weapon.effects` namespace;
   `api/particles/particles.js` supplies `weapon.impact` and
   `weapon.tracer` with validated parameters and
   `api/types/northstar-engine.d.ts` declares these options.
4. **Canonical gameplay** in `api/weapon/effects.js`: the existing
   `shot.shotRay.from/to`, `shot.hit.fraction`, optional `hit.normal` and
   `hit.surface` drive visual effects. No second raycast or damage is performed.
   If no surface metadata exists, `unknown` is explicit. A blocked ray does
   not emit a tracer/impact; miss emits tracer only.
5. Composed `api/northstar/bootstrap.js` from the modular manifest,
   not a second hand-written implementation.

## Verification actually completed

- Standalone GCC syntax-only compile: `fps_weapon_effects.cpp` PASS.
- Standalone GCC syntax-only compile: `fps_weapon_effects_smoke.cpp` PASS.
- Standalone GCC syntax-only compile:
  `weapon_fx_sprite_batches_smoke.cpp` (including sprite header) PASS.
- Standalone GCC C++17 syntax-only compile:
  `window_script_bindings_host.cpp` with UNICODE and the build-provided
  version macro supplied for isolated QA: PASS.
- `node tests/weapon_effects_shared_smoke.cjs` PASS: verified flash, recoil,
  casing physics orchestration, authoritative tracer/impact and blocked/miss cases.
- `node tests/engine_api_modularity_smoke.cjs` PASS: bootstrap exactly equals
  ordered module sources, class owners unique and syntax valid.
- `node tests/gameplay_scripts_smoke.cjs` PASS.
- `git diff --check` PASS (not a full CI pipeline).
- New CMake smoke target:
  `northstarcpp_weapon_fx_sprite_batches_smoke`, registered but NOT executed.
- Native `northstarcpp_fps_weapon_effects_smoke` has new impact/tracer assertions,
  but was NOT executed on a complete engine build.

## Explicit blockers and remaining work

- CMake rebuild initially stopped because asset-pipeline registry reported
  removed/renamed `characters/ellie/README.md`,
  `characters/isaac/.gitignore`, `characters/isaac/README.md`.
  This task must not prune/overwrite unrelated asset state.
- Later, `out/build` was absent from the workspace; no production EXE,
  `dist`, or GPU-provider runtime was replaced.
- Standalone link of the new sprite smoke was not possible without the engine
  math library; syntax compile passed, **native execution not verified**.
- Full Windows CMake compilation and linkage of editor script bindings
  remain unverified despite passing isolated C++17 syntax check.
- Existing tests `weapon_ballistics_shared_smoke.cjs` and
  `engine_api_factory_smoke.cjs` fail on outdated test stubs for currently
  nested engine API capabilities; not attributable to these VFX edits.
- For actual reference parity, implement and test a general VFX scene graph,
  projected/world decals, GPU particle simulation, LOD/occlusion/culling,
  scene/material surface categories from Physics, fire/explosion/weather
  effects, muzzle dynamic lighting, proper impact audio and renderer-owned
  GPU readbacks in D3D12/Vulkan.
- The impact mark here is a **temporary alpha quad**, not an actual projected
  texture decal; the tracer is optical and does not simulate a second projectile.
- The effects are not proven visually equal to the attached reference:
  no rendered side-by-side or target-game assets/animations measurements.
- No commit or push performed; do not claim release integration.

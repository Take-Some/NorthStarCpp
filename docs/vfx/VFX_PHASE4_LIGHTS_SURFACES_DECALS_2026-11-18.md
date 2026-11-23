# NorthStarCpp — VFX Phase 4: muzzle lighting, physical surfaces, decal projection

Date: 2026-11-18. State: working tree; **not a production release**.
The reference archive `vfx(2).zip` contains separate weapon, decal,
CPU/GPU particle, explosion, fire, cloud and weather systems. We retain the
architecture lessons and use original NorthStarCpp implementation, not copied
third-party code.

## Verified implementation

### 1. Dynamic muzzle lighting via existing renderer extension

- New `modules/viewport/viewport_weapon_fx_lights.hpp`.
- In `viewport_draw.cpp`, append a short-lived point light for current
  `FpsWeaponEffects::visuals()` kind 0 after authored and sky lights.
- No replacement of scene lights and no scene entity/physics body created.
- Per-frame budget: at most 4 muzzle lights and no more than the provider
  `NORTHSTARCPP_RENDER_MAX_DYNAMIC_LIGHTS` total.
- Duplicate close muzzle glints share one source. Linear RGB is warm
  (1.0, 0.59, 0.24), intensity 4.1 × fade², radius 1.50–2.15 meters.
- D3D11, D3D12, Vulkan share the same `render_lights_api.h`; actual
  GPU light intensity/tonemap acceptance remains to be measured.
- New native `northstarcpp_weapon_fx_flash_lights`: **CTest PASS**.

### 2. Surface classification and authoritative contact normal

- `window_script_bindings_host.cpp` sweep result now exports real
  `PhysicsCastHit::normal` (x/y/z), in addition to
  `materialId` and `triangleIndex`.
- `api/types/northstar-engine.d.ts` now declares the normal and documents
  Jolt `PhysicsSurface ABI` physical material IDs.
- `api/weapon/effects.js::WeaponEffects.surfaceFromHit` maps:
  0 unknown; 1 dirt→soil; 2 grass→soil; 3 metal→metal;
  4 mud→soil; 5 snow→soil; 6 stone→concrete; 7 water→none;
  8 wood→wood. Explicit validated named `hit.surface` takes precedence.
- Water returns `null` to suppress false *dusty hole* projection;
  a true splash effect still needs its own implementation.
- Uses the original ballistic sweep result. No extra world raycast.
- The physical sweep radius means the hit fraction is at swept sphere center;
  projector tolerates that contact distance pending exact triangle contact
  correction and a dedicated projected-decals depth integration.
- JavaScript `weapon_effects_shared_smoke.cjs` verifies the categories,
  blocked/miss/hit cases, and water suppression: **PASS**.

### 3. Actual triangle-clipped impact projection (bounded foundation)

- New provider-neutral `vfx_decal_projection.hpp`:
  oriented world-space projector, triangle-vs-volume clip, UV mapping,
  collision-normal depth bias, geometry/parameter validation and bounded
  output. No viewport or graphics dependency.
- `viewport_weapon_fx_projected.hpp` uses the existing world material
  triangle batches to build a translucent Material V2 layer. AABB triangle
  rejection avoids the incorrect vertex-inside-box check for large floors.
- Uses `ViewportFrameScratch::projected_decal_vertices`, not a persistent
  scene mesh. Max 8 active projectors, 240k visited source vertices and
  1,536 generated vertices per frame, rather than unlimited CPU work.
  Mark origins successfully projected are tracked within frame scratch;
  the old billboard mark is suppressed for those origins to avoid double
  drawing, while unsupported surfaces keep their fallback.
- The prior billboard mark remains fallback for providers/materials without
  suitable triangle geometry. CPU-skinned and moving geometry are **not yet**
  attached for long-lived projected decal storage.
- New `northstarcpp_vfx_decal_projection` compiled/ran: **CTest PASS**,
  including floor/wall, UV bounds, tilted normals, and scan limits.
- `weapon_fx_sprite_batches_smoke.cpp` now also exercises the
  actual Viewport material batch submission of a projected decal.
  Manual CMake-equivalent compile/link using the fresh smoke object and
  existing runtime libraries (without attempting the locked NSP repack)
  produced an isolated `out/build/northstarcpp_weapon_fx_sprite_batches_qa.exe`.
  **PASS: six sprite batches, two real clipped projected triangles,
  294 transient vertices**. GPU framebuffer acceptance is still pending.
- The actual `viewport_draw.cpp` compile command retrieved from Ninja and
  rerun with `-fsyntax-only` using the full CMake flags: **PASS** after
  the decal projection and muzzle-light integration.

## Builds / regression status

- `cmake --build out/build --target northstarcpp_player`: **PASS**;
  this includes `window_script_bindings_host.cpp` and existing Viewport
  objects. Note the later projector integration is **not** covered by that
  earlier successful Player link.
- `northstarcpp_fps_weapon_effects` **PASS**.
- `northstarcpp_weapon_fx_sprite_batches` **PASS** before the added
  projected-triangle smoke assertion. The new assertion was syntax-checked
  but not yet linked/executed.
- `northstarcpp_weapon_fx_flash_lights` **PASS**.
- `northstarcpp_vfx_decal_projection` **PASS**.
- Node: `engine_api_modularity_smoke`, `weapon_effects_shared_smoke`,
  `engine_weapon_api_smoke`, `gameplay_scripts_smoke`: **PASS**,
  after canonical bootstrap composition.

A later CMake build was blocked by `WinError 5` replacing
`out/build/archive/northstar_shared.nsp` while a separate process kept
it open. The archive/other processes were deliberately left untouched.
This is a build-artifact lock, not evidence of a C++ compiler failure.
No GPU frame captures, Vulkan parity measurements, or production deployment
are claimed for new projector or muzzle lights.

## Still outstanding, NOT represented as complete

1. A persistent, entity-attached DecalManager with GBuffer/deferred
   projection; resolve material/triangle topology, skinning and scene
   motion on both Vulkan and D3D12. Current short-lived projection is not
   a full persistent decals solution.
2. Actual GPU particle simulation/compute and indirect draw/async compute
   per renderer provider; current particles are analytic CPU events uploaded
   through Materials V2 transparent batches.
3. Separate replaceable `Engine.VFX` services for explosions, fires,
   weather, splashes, and per-surface impact audio, with fixed-step scheduling
   and GPU budgets. Not implemented in this stage.
4. `NorthStarFirstPersonPlatform/main.nscn` contains the legacy
   `Explorer` Pawn and 41 authored entities, but **no SkeletalMesh entity**.
   Do not blindly replace its legacy PistolWeapon with WeaponController:
   the canonical path requires stable skinned holder, muzzleLocal and
   ejectionLocal sockets, grip bone and a calibrated visible YDD.
   `AbbyPistolDemo` already uses a canonical WeaponController with
   preliminary local dimensions. It is the migration reference; actual
   frame-by-frame socket GPU calibration remains pending.
5. Dedicated in-scene GPU readbacks for muzzle illumination on materials,
   projectile contact, particle alpha, transparent sorting and decals;
   p50/p95/p99 CPU/GPU timing under burst fire, FPS and memory.

No unrelated scene, original YDD/YCD, packed NSP, production dist, user
process, commit or remote branch was overwritten by this task.

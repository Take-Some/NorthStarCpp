# NorthStarCpp — GTA V Source Architecture: Capability Gap Audit

Date: **2026-11-19**. Review type: **read-only, high-level static architecture comparison**.
Target: **NorthStarCpp 0.7.2 working tree**, not a released runtime build.

## Scope and method

The requested reference is the user's local directory:
`C:\Games\gta v source code\GTAV Source\src\dev_ng\game`.

The folder contains 6,344 files in the sampled tree (including archives,
project files, headers, C++ implementation, shaders and support material).
Directories examined include `streaming`, `scene`, `renderer`,
`vehicleAi`, `Vehicles`, `pathserver`, `Peds`, `task`, `physics`,
`animation`, `ik`, `timecycle`, `vfx`, `audio`, `camera`,
`SaveLoad`, `replaycoordinator` and `script`. Representative
headers and source files were inspected for interfaces and boundaries.

This is **not** a complete line-by-line security audit or benchmarking of GTA V.
A symbol observed in the reference proves a *design surface*, not its
effectiveness under current hardware. Source/test files in NorthStarCpp
likewise prove implementation presence, not runtime parity or a passing
post-change regression. Where gaps are proposed below, they are engineering
judgments against existing code and QA coverage.

**Legal/engineering boundary:** This is a study of high-level architecture.
Do not copy proprietary GTA V implementation, data, shaders, identifiers,
assets or files into NorthStarCpp. Independent C++ designs, independently
authored content, and original tests are mandatory.

### Supporting machine-readable backlog

[architecture/gtav_reference_gap_backlog.json](../../architecture/gtav_reference_gap_backlog.json)
enumerates 14 workstreams, reference paths, NorthStarCpp implementation
paths, current test files, gaps and proposed measurable acceptance criteria.
All 14 groups were checked: zero missing cited reference/local/test paths.

## Reference anatomy: significant observations

| Domain | Selected source files under reference root | Observed structural capabilities |
| --- | --- | --- |
| Asset/scene streaming | `streaming/streamingrequestlist.h`, `scene/streamer/SceneStreamer.h`, `streaming/zonedassetmanager.h` | Request/prestream state, entity priority/cutoff, focus-driven zones |
| World visibility and LOD | `scene/lod/LodMgr.h`, `renderer/occlusionAsync.cpp`, `renderer/RenderListBuilder.h` | LOD filtering/fading, occlusion tests with Hi-Z input, grouped draw lists |
| Deferred renderer | `renderer/Deferred/DeferredLighting.h`, `renderer/RenderTargetMgr.h` | Separate deferred light management and named render targets |
| Traffic and handling | `vehicleAi/VehicleIntelligence.h`, `vehicleAi/VehicleAILodManager.h`, `vehicleAi/junctions.h`, `Vehicles/handlingMgr.h`, `Vehicles/Transmission.h` | PID steering, time-distributed AI, junction semantics, authored driving/traction/transmission |
| NPC and pathfinding | `Peds/PedIntelligence.h`, `task/System/TaskManager.h`, `task/Combat/CombatDirector.h`, `pathserver/PathServer.h` | Event-driven decisions, multiple task phases, combat coordination, explicit navigation request policy |
| Physics queries | `physics/WorldProbe/shapetestmgr.h` | Async worker and queued shape-test submissions in addition to synchronous requests |
| Animation and IK | `ik/IkManager.h`, `ik/solvers/ArmIkSolver.h`, `ik/solvers/LegSolver.h`, `animation/AnimManager.h` | Request-driven body-part solvers and animation dispatch |
| Weather/FX | `timecycle/TimeCycle.h`, `timecycle/TimeCycleAsyncQueryMgr.h`, `vfx/gpuparticles/PtFxGPUManager.h`, `vfx/decals/DecalManager.h` | Extensive environmental parameters, async environment queries, GPU rain drop/mist/ground systems, async decal handling |
| Audio | `audio/audiozones.h`, `audio/dynamicmixer.h`, `audio/audiogeometry.h` | Scene audio zones, mix patches and spatial geometry hooks |
| Camera | `camera/base/BaseDirector.h`, `camera/helpers/NearClipScanner.h` | Camera director, transitions and geometry-sensitive near clipping |
| Persistence | `SaveLoad/savegame_data.h`, `SaveLoad/savegame_load.h`, `replaycoordinator/` | Distinct save-load and replay-oriented subsystems |

These examples represent engineering concepts. This audit copies **no
reference source code**.

## Current NorthStarCpp: implemented foundation vs. further work

### 1. Open world, streaming, residency — P0

NorthStarCpp already has `SceneCellAsyncResidency` in
`engine/northstarcpp/modules/host/scene_chunk_streaming.cpp`, tiered
`AssetStreaming` priorities in `host/asset_streaming.cpp`,
`SceneSpatialIndex` in `host/scene_world.cpp`, and HLOD baking.
Unlike treating scene streaming, geometry residency and asset preloading
as independent services, the next step is a single **StreamBudgeter**:

- Prioritize render mesh, collider, audio, animation and texture requests
  by distance, projected relevance, player velocity and hard gameplay needs.
- Coordinate IO jobs, CPU decode, GPU uploads, physical residence and
  eviction with explicit memory and frame-time quotas.
- Use cancellation/debouncing on teleport, camera direction changes and
  sector transitions; prevent stale result publication.
- Preserve physics for accessible routes even if visuals degrade to HLOD.

**Acceptance:** KaylaNightCity camera+Jolt traversal, reverse/teleport,
asset release, bounded memory, no missing near colliders, reproducible
p95/p99 CPU/GPU/IO latency; use
`tests/asset_streaming_internal_smoke.cpp` and
`tests/scene_hlod_baker_smoke.cpp` as foundations.

### 2. Render visibility, GPU scheduling, backend parity — P0

The reference exposes an occlusion test path with Hi-Z input and
a multi-stage draw-list builder. NorthStarCpp already has a multi-provider
Render Graph and a G-buffer. However, an equivalent validated
Hi-Z/occlusion contract and identical cross-backend visibility result
were not established by this review.

Introduce a **provider-neutral VisibilityPass**:
frustum + distance/hysteresis + Hi-Z occlusion + explicit transparent,
foliage, skinned and large-object policies. Treat disocclusion and
camera cuts conservatively so gameplay objects are not hidden.
Group draws by material/geometry; report actual submitted draws and
culled bounds. Validate independent Vulkan/D3D12 paths.

Continue closing the *known* TimeCycle sky/color discrepancy and
the intermittent D3D12 `0xC0000005` (stack involved ScriptRuntime input
JSON). These are release blockers; this source study does not fix them.

**Acceptance:** same scene and camera path, false-occlusion count zero
in golden shots; report visible instances, draw calls, CPU submit,
GPU pass timing, HDR/SDR error and p95/p99. No target FPS or
performance uplift is claimed without measurements.

### 3. Vehicles and traffic — P0/P1

The reference's traffic system separates junction semantics, steering
decision/control, prioritized AI updates and vehicle handling.
NorthStarCpp has
`host/vehicle_junction_control.hpp`,
`host/vehicle_traffic_ai.hpp`, `host/vehicle_ai_lod.hpp`,
`editor/window_vehicle_lane_awareness.inc`, and Jolt-driven
`vehicle/native/vehicle_physics.hpp`.

**Missing integration to establish:** stop-line approach and turn
restrictions, conflicting-green prevention for independently authored
signals, explicit intersection occupancy/reservation, predictive gap
acceptance, recovery from blocked lanes, dynamic population density
and a common AI/physics schedule that never throttles collision safety.

Keep two distinct workstreams:
- **P0 Road Control:** junction conflict arbitration, lane topology,
  predictive braking, red/yellow/green, turn movement, deadlock recovery.
- **P1 Dynamics and scalability:** driveline, transmission, suspension,
  tyre adhesion, stability assists and AI LOD at traffic-scale.

**Acceptance:** seeded four-way intersection tests including pedestrians,
emergency stopping and variable Δt, then 100+ cars under an explicitly
specified test hardware/profile; no false crossings, contact tunnelling,
passenger jitter or unbounded p99.

### 4. Pedestrian AI, tasks and crowds — P0

The reference separates task processing stages (physics,
post-movement, camera and render) and directs combat/event reactions.
NorthStarCpp already has `navigation_navmesh.hpp`,
`navigation_crowd.hpp` and `window_runtime_ai_controllers.inc`.

A common **engine.ai.task scheduler** would avoid script-local
AI implementations diverging from core systems. Proposed phases:
**Perception → Decide → Reserve/Nav → Steering → Physics → Animation → Event**.
Add interrupt priority, task version/lifetime, cooldown, budgeted
work distribution and deterministic event snapshots. NPC/traffic
interactions should use consistent spatial snapshots.

**Acceptance:** persistent NPC navigation across sector boundaries,
vehicles and moving carriers, task cancellation after despawn, and
repeatable crowd simulations without stale steering or duplicate collision.

### 5. Physics query service — P0

The reference's shape-test manager exposes bounded asynchronous requests
and worker scheduling. NorthStarCpp's Jolt provider already handles
colliders and native physics; the suggested upgrade is an independently
implemented **PhysicsQueryBatch**, not replacement of Jolt.

It should expose typed raycast/sweep/overlap/query-mask requests,
fixed-step snapshot ownership, cancellation IDs, deterministic
completion order and provider-independent error semantics.
No completion is allowed after a destroyed scene/provider without an
explicit safe cancellation result.

**Acceptance:** query stress, scene reload/despawn while requests are
in flight, collision-channel matrix correctness, controlled memory
growth, measured CPU p95/p99.

### 6. Weather, TimeCycle, GPU particles and world surfaces — P0/P1

NorthStarCpp already has Weather/Interior/Underwater volumes,
priority blending, an async ambient query worker, GPU VFX paths,
wet/snow-related asset types, a decal manager and procedural
precipitation PCM. The reference organizes GPU rain droplets, mist
and ground interaction and independently schedules decals.

**P0:** run one authoritative weather snapshot through
TimeCycle → GPU particle pass → depth/collider contact → decals/surface
wetness/snow → world material G-buffer → sound.
Do not maintain separate, unsynchronized TimeCycle clocks in VFX,
physics and audio.

**P1:** extend typed optical environment parameters (including interior
and portal transitions), cloud shadow interaction and underwater
postprocessing. The existing Qt offscreen timeline smoke is not a
GPU-pixel acceptance test.

**Acceptance:** documented dry/rain/snow/tunnel/underwater captures
on Vulkan and D3D12, bounded particle counts, deterministic decals,
consistent wet material roughness/color and audio gains.

### 7. IK/animation, camera and audio — P1/P2

- **IK (P1):** reconcile `animation/procedural_ik.cpp`,
  `animation/posture_ik.cpp` and first-person weapon grip under
  one skeleton-authoritative priority stack. Enforce two-hand weapon
  constraints and solve/reproject after animation/physics in a
  deterministic frame stage. Acceptance includes multi-character rigs,
  ADS captures, no crossed wrists or disappearing arms.
- **Audio (P1):** keep NorthStar Audio's existing multivoice PCM and
  underwater low-pass ABI; extend optional bus/DSP features for
  room reverb, portal-aware occlusion, environmental sends, ducking
  and continuous weather transition. Confirm real-time callback budget
  and original PCM captures.
- **Camera (P2):** `camera.hpp` already has `CameraDirector` with
  priorities and blending. Avoid another camera framework; unify the
  authoritative View Origin and camera cut/near-clip policy across
  renderer culling, weapon viewmodel, physics and audio.
- **Save/replay (P2):** version and migrate `host/save_game.cpp`
  snapshots and add an optional bounded deterministic replay/event ring
  only if needed by tests/gameplay. The reference has separate
  `SaveLoad` and `replaycoordinator`, but does not justify cloning
  their historical implementation.

## Priority plan and dependencies

| Wave | First deliverables | Dependency / gate |
| --- | --- | --- |
| **P0-A: Baseline and safety** | D3D12 crash instrumentation, cross-backend test fixture, per-domain FrameQoS counters | No unverified 'production ready' claim; source/test provenance attached |
| **P0-B: World and Visibility** | StreamBudgeter + stable collider residency + GPU Hi-Z visibility | A single cell/asset schedule; safe fallback across teleport/camera cuts |
| **P0-C: Simulation** | PhysicsQueryBatch + AI Task Scheduler + traffic intersection control | Fixed-step snapshots, cancellation and consistent frame ordering |
| **P0-D: Weather integration** | Depth/collision precipitation, surface decals and a single TimeCycle/Audio/VFX snapshot | Vulkan/D3D12 image acceptance and scene walkthrough |
| **P1: Refinement** | Vehicle suspension/traction, unified IK, Audio bus/DSP, typed indoor environment | Authoring UI and repeatable benchmark/PCM/pose captures |
| **P2: Finishing** | Camera mode continuity, versioned save/migration, optional replay diagnostics | Full-game tests, release packaging and clean-machine certification |

**Suggested FrameQoS contract:** collect per-frame CPU frame and
submit, GPU pass timings, draw counts, GPU memory, active cells,
deferred asset requests, AI scheduled/deferred work, physics query
counts/latency, active particle/decal count and audio DSP callback time.
Report p50/p95/p99 and reproducible hardware/provider/settings.
Any 16.67 ms or 33.33 ms budget is a **target to choose**, not an
observed baseline.

## What not to transfer from the reference

- Proprietary C++ classes, algorithms, shaders, source bodies,
  assets, metadata, binary formats and platform-specific console jobs.
- Historic Rage engine threading/PS3/Xbox-specific decisions
  that contradict NorthStarCpp's portable provider ABI and modern
  Vulkan/D3D12 scheduling.
- Hard-coded global managers and unchecked resource pointers where
  the existing typed service registry, generation IDs and cancellation
  rules provide safer ownership.
- Unmeasured claims of visual parity or performance merely because a
  similarly named GTA V subsystem exists.

## Evidence and disposition

All 14 proposed packages have verified **existing source and test
paths** in the local reference and NorthStarCpp workspaces. The
assessment deliberately did **not** execute unknown external binaries
or scripts, compile the reference project, copy its code, or modify any
NorthStarCpp engine source. No end-to-end FPS/performance gains are
claimed.

The primary owners for current supported features remain
[NorthStarCpp Capability Registry](../CAPABILITIES.md) and
[Current Engineering Status](../CURRENT_STATUS.md). This dated
document is a planning comparison, **not** an override of the feature
registry or production acceptance policy.

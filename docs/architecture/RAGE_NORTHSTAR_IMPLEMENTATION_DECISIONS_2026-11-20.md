# NorthStarCpp vs GTA V/RAGE — architecture transfer decisions
Date: 2026-11-20
RAGE snapshot inspected: `C:\Games\gta v source code\GTAV Source\src\dev_ng`
NorthStar working tree: `C:\Users\Kayla\Documents\NorthStar\NorthStarCpp`
Status: source-based, read-only comparison, with current P0 reports reconciled. NOT a full RAGE source audit, build, gameplay A/B benchmark, licensing determination, or equivalence proof.

## Executive decision
DO NOT transplant Rockstar source or rebuild RAGE inside NorthStar. Keep native NorthStar Flecs, Jolt/Bullet, D3D12/Vulkan, V8, CEF, NEF8, Qt. Independently implement the architecture patterns that make those systems cooperate: resource identity/lifecycle, fixed-tick epoch, provider-reversible world rebase, hierarchical async navigation, versioned persistence, and cross-provider QA.

## Verified local evidence (paths relative to source tree)
GTA V/RAGE:
- `rage/framework/src/streaming/streamingengine.h`: explicit streaming interface, request processing, memory/allocation telemetry, pre-loaded update, resident-object ownership and reference management.
- `rage/framework/src/entity/archetypemanager.h`: archetype factories, stable model identity, and distinct streaming/model indices.
- `game/pathserver/PathServer.h`: documented queued path requests, asynchronous handle lifecycle, dedicated worker, readiness polling, navmesh line-of-movement, dynamic object/cover considerations.
- `game/vehicleAi/driverpersonality.h`: data-oriented behavioral dimensions for drivers: ability, aggression, reaction/stop distances, lights, overtaking and lane-change decisions.
- `game/SaveLoad/savegame_data.h`: game-specific save data registry and script-data categories (this header alone does not prove a generic versioned migration implementation).
- `rage/framework/src/fwanimation`, `rage/suite/src/crmotiontree`, `rage/suite/src/crposedb`, `game/renderer`: source directories confirm specialized animation/motion/pose and graphics domains, NOT measured runtime feature parity.

NorthStar active examples:
- `engine/northstarcpp/modules/api/include/northstarcpp/core/world_rebase.hpp`: transaction, require-all participants, rollback, revision guard, write scope.
- `engine/northstarcpp/modules/api/include/northstarcpp/scene_world.hpp`: strict barrier entry requiring ECS/Physics/Animation/Camera/WorldPartition/Navigation/Render; full concrete participants not wired.
- `engine/northstarcpp/modules/host/scene_chunk_streaming.cpp`: NEF8 read->decode using RuntimeTaskGraph, shared asset_tasks(), VFS generation cancellation.
- `engine/northstarcpp/modules/api/include/northstarcpp/runtime_task_graph.hpp`: resource read/write hazard DAG, phase budgets, frame epochs.
- `engine/northstarcpp/modules/api/include/northstarcpp/gpu_asset_residency.hpp`: CPU decode->GPU upload->resident->fence-safe evict, resource ref counts, GPU budgets; does not by itself prove Physics readiness is coordinated.
- `engine/northstarcpp/modules/api/include/northstarcpp/navigation_navmesh.hpp`: physics-rasterized layered walkability/A*, bounded max_side, partial long paths, per-frame build budget.
- `engine/northstarcpp/modules/api/include/northstarcpp/player_blueprint_motor.hpp`, `player_character_components.hpp`: CharacterMotor v1/v2 authored presets and explicit lossless migration.
- `engine/northstarcpp/modules/host/save_game.cpp`: bounded atomic .nsave write; game-wide state restore/migration unproven.
- `engine/northstarcpp/modules/render/d3d12` and `modules/render/vulkan`: working graphics providers; no same-scene GPU visual parity accepted.
- `engine/northstarcpp/modules/editor/window_script_bindings_host.cpp`: read-only World Origin snapshot exposed through real Player V8 binding.

## Prioritized implementation matrix
| Priority | Domain | Keep (already exists) | Implement independently | Concrete acceptance |
| --- | --- | --- | --- | --- |
| P0.1 | Fixed-tick World Origin | Core Math, WorldOrigin/RuntimeFrameEpoch, transactional coordinator, versioned V8 snapshot | reversible ECS/Jolt/Bullet/Camera/Animation/Nav/Partition/Render adapters, global barriers, rollback & epoch publication | Moving passenger stays attached after rebase, zero mixed-origin frame, failure restores original transforms |
| P0.2 | Unified Resource Lifecycle | AssetStore/VFS, NEF8 TaskGraph, GPU residency/VRAM budgets, SceneWorld, PhysicsScene | one per-resource immutable identity/generation, CPU+GPU+Physics readyness states, cancellation, ref/owner graph, fence-aware unload, device-lost recovery | Scene cell never activates collision/visual before required resource ready, no stale result/early free, memory budgets upheld |
| P0.3 | Player frame scheduler | TaskScheduler, RuntimeTaskGraph with read/write conflict edges, Player frame timing | integrate graph into simulation prep, fixed physics tick and render immutable snapshot publishing; avoid blocking workers on physics/render thread | ordered phases, stale jobs cancelled, predictable pause/step, zero blocking disk/CPU decode on frame |
| P0.4 | Physics/vehicles | Jolt, Bullet, vehicle service, CharacterMotor & collision APIs | moving-frame velocity/acceleration, seat/support anchors, interpolation, contact persistence and collision residency handoff | stationary/moving city, boarding/exit, player walk on carrier, no tremor/disappearance, quantitative positional error |
| P0.5 | API & entity identity | stable Scene entities, Flecs, Script Host, schema | uniform generation-aware handles to Asset/ECS/Physics/Render, versioned API boundaries and explicit lifetime/permissions | stale handle cannot mutate new actor, typed V8 errors, undo/redo and hot reload identity stable |
| P1.1 | World Partition & HLOD | SceneWorld sectors, HLOD, spatial index, portal/frustum | connect visibility, collision, assets, navigation, world origin and residency by per-cell state machine | high-speed traversal stress 15+min, bounded p95/p99, no colliders missing under player |
| P1.2 | Navigation/AI | local layered A*, crowd hooks, AI controller | async path handle/service, coarse-to-fine cross-sector graph, dynamic obstacle invalidation, pedestrian/car tactical behavior | 20-50 NPC moving across cells, cancel/update requests, deterministic budget & no deadlocks |
| P1.3 | Animation | skeleton, IK, root motion, animation graph | pose cache, upper/lower-body masking, authoritative root motion↔physics integration, scene-relative mounted rigs | avatar locomotion/aim/reload on moving car, no frame drift/hand crossover, measured CPU cost |
| P1.4 | Persistence | .nsave atomic slot/checksum, Scene V3 and component schemas | authoritative versioned gameplay snapshot, stable entity links, migration, streaming restart order, recovery | save/load moving vehicles/NPC/quests at same world epoch, rollback corrupt save |
| P1.5 | GPU QA & profiling | Render Graph, D3D12/Vulkan, GPU VFX, FrameProfiler | same-scene golden-image comparisons, GPU timestamp passes, resource telemetry and driver reset tests | image/depth/shadow thresholds, same scene frame p50/p95/p99 and memory on each provider |
| P2 | replay/net, cloth, fracture, further fidelity | selected dormant or prototype code | ONLY if first playable requires it | explicit playable feature requirements before expanding engine |

## Proposed original NorthStar contracts (conceptual, no Rockstar implementation)
- `ResourceHandle {type, id, generation}`: generation prevents recycled ID and stale completion.
- `ResourceResidency {unloaded, queued, reading, decoded, uploading, physics_ready, render_ready, active, retiring, failed}`: multi-dimensional readiness; a scalar state alone is insufficient if Physics and GPU readiness are independent.
- `RuntimeFrameEpoch {origin revision, scene generation, asset generation, fixed tick}`: already defined; require it on every async world mutation/publication.
- `WorldRebaseParticipant {prepare, apply, rollback}`: exists; implement provider-owned adapters and barrier integration, not imitation fake participants.
- `PathRequest {handle, start, goal, nav layer, scene epoch, priority, cancel}`: implement on existing navigation service + TaskGraph; do not clone GTA path thread.
- `SaveSnapshot {schema version, entity stable IDs, world epoch, components, physics/vehicles/AI, script state}`: explicit migrate/validate then atomic publish.

## Execution stages
1. **P0 verification and barrier:** establish one tick owner, add physics, ECS and animation coordinate adapters behind feature flag; test rollback; do not auto-enable before all participant domains have implementation.
2. **Resource coordination:** one resource handle/registry atop current AssetStore & GPU manager; integrate SceneWorld and Physics collision readiness, CPU/GPU fences and cancellation.
3. **World runtime:** hierarchical nav and dynamic traffic avoidance, stable animation/vehicle moving-base, versioned world save.
4. **First playable acceptance:** use a real city scene with Pawn+weapon+vehicle+NPC+weather+save/load. Run on D3D12 and Vulkan; collect p50/p95/p99 and videos/golden frames.

## Explicit exclusions and risk
- Do not replace Jolt with RAGE physics, Flecs with RAGE entities, Vulkan/D3D12 with RAGE hardware API, V8 with GTA scripting, or NEF8 with proprietary RPF.
- Do not transfer Rockstar implementation source, private shaders, asset formats verbatim, GTA assets or dependencies into NorthStar unless independently cleared permissions exist. This assessment uses architectural observations and self-authored recommendations only.
- The GTA snapshot's license/provenance, missing dependencies and build completeness are not established. Presence of a RAGE type or header is not evidence that NorthStar lacks its equivalent.
- This work does NOT alter compiled engine, game assets, source integration or production `dist`. No commit or push.
- The current repository has numerous unrelated modifications and deletions; do not reset/clean them as part of comparison.

## Current test evidence and scope limits
Prior NorthStar phase reports recorded Player/Qt Editor build PASS, selected runtime P0 tests 12/12 PASS and streaming/residency 8/8 PASS, but the full production city, moving-carrier long-run, and GPU image A/B remain unverified. Those reports are point-in-time results, not new QA executed by this comparative review. Navigation parity, full GTA/RAGE features and exact benchmark differences cannot be certified by selective headers.

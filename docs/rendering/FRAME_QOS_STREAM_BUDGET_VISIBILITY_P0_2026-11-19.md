# NorthStarCpp — FrameQoS + StreamBudgeter + VisibilityPass (P0, Phase 1)

Date: 2026-11-19. Engine tree: CMake version 0.7.2 (working tree).
Scope: independent engine implementation of the first priority milestone.
This document is **not** a certification of full GPU Hi-Z occlusion or a
claim of improved game FPS.

## Integrated architecture

### FrameQoS — one frame clock, normalized metrics

Files: `engine/northstarcpp/modules/shared/frame_qos.hpp`,
`engine/northstarcpp/modules/shared/frame_profiler.hpp`.

The existing `FrameProfileScope` remains the authoritative runtime
frame scope. A fixed-size, allocation-free `FrameQosSnapshot` collects
streaming requests, resident assets/cells, prefetch starts/deferred,
candidate visibility objects and coarse rejected draws.

`FrameProfiler::report()` extends the existing profile JSON with
`qos`: cumulative prefetch starts/deferred and visible candidates/rejected,
plus queue, resident-cells and pending/resident-bytes peaks. The CPU,
GPU, interval and stage p50/p95/p99 are unchanged. No GPU readback is
introduced to collect the QoS counters, and the feature is dormant
when `NORTHSTARCPP_PROFILE_FRAMES` is not enabled.

The counters explicitly cover **instrumented sources**, not a
fully instrumented graphics provider or all GPU resident textures.

### StreamBudgeter — admission, not a second asset loader

Files: `engine/northstarcpp/modules/host/stream_budgeter.hpp`,
`engine/northstarcpp/modules/editor/window_scene_streaming.{hpp,cpp}`.

`WindowSceneStreaming::prefetch_assets` used to start at most eight
new requests per update, unconditionally. It now calls a deterministic
`StreamBudgeter` that checks previous frame-duration input,
the real `AssetStreamingStats::queued` and resident bytes.

Default policy: eight new requests under nominal conditions; two
under high frame time (greater than 120% of 33.333 ms), a queue with
48+ entries, or resident bytes at/above 256 MiB. A four-update recovery
hysteresis avoids immediate return to full prefetch load. Priority
ordering in the existing loader remains unchanged. Critical requests
have a guaranteed *policy allocation*, subject to loader capacity;
the policy does not guarantee an I/O completion if the decoder queue
is full.

The existing `AssetStreaming` async worker, request priority,
mounts, VFS, Jolt collision/scene residency and HLOD ownership are
**not duplicated or replaced**. The budget applies only to new
window-level asset prefetch starts, not native GPU uploads, chunk
decoding, physics collider retention or the engine's total memory.

### VisibilityPass — conservative real CPU draw-rejection baseline

Files: `engine/northstarcpp/modules/render/shared/visibility_pass.hpp`,
`engine/northstarcpp/modules/viewport/viewport_draw.cpp`.

A standalone, allocation-free view/bounding-sphere test rejects objects
completely behind, outside the extended cone or beyond the view range.
Invalid or missing bounds are accepted, never rejected.

In the runtime game Viewport (not editing/gizmo), the test is applied
**only to static, asset-free authored cube geometry with valid
simple bounds**. For safety the radius is expanded 2× plus a minimum
8-metre radius; the test uses a deliberately wide field of view.
It does **not** change the collision world, authored visibility, asset
residency, world HLOD, player Pawn, weapon attachments, selected actor
or native YDR/YDD models with unknown mesh bounds.

No GPU depth pyramid, async occlusion query, temporal Hi-Z history or
cross-backend GPU VisibilityPass has been implemented yet. Candidate and
rejection counts are reported only when profiling is active.

## Tests and verification

New unit/integration smoke:
`tests/frame_qos_visibility_smoke.cpp`, CMake/CTest name
`northstarcpp_frame_qos_visibility`.

It verifies:
- frame-pressure, memory-pressure and backlog admission;
- recovery hysteresis and reset;
- view-front, behind, side, camera-overlapping and invalid bounds;
- JSON aggregation and queue-peak visibility counters;
- compatibility with the existing `northstarcpp_frame_profiler` smoke.

The new test and existing frame-profiler smoke both built and **PASS**.
The modified `window_scene_streaming.cpp`, `viewport_draw.cpp`, and
`window.cpp` each passed **direct compiler syntax checks** using their
original compile command from `out/build/compile_commands.json`.

After the transient shared build-directory regeneration conflict,
**`northstarcpp_player.exe` and `northstarcpp_viewport` built successfully**
with the modified source, including D3D12/Vulkan/Jolt dependencies.
The Qt Editor target still has **no confirmed successful final build**
from this milestone because a parallel process held `render_d3d12.dll`
(`ld: Permission denied`) during linking. Do not terminate unrelated
processes or replace active DLLs to circumvent the lock.

### Repeated KaylaNightCity game-frame QA (after build)

Both backends completed **1,000/1,000** captured profiling frames with
exit code zero. JSON reports are retained at
`out/qa/frame_qos_milestone/vulkan.json` and
`out/qa/frame_qos_milestone/d3d12.json`, with full profile records.

| Measure | Vulkan | D3D12 |
| --- | ---: | ---: |
| CPU frame wall p95 / p99 (ms) | 56.005 / 62.869 | 68.065 / 71.786 |
| GPU frame p95 / p99 (ms) | 17.786 / 18.069 | 25.580 / 26.084 |
| Scene streaming CPU p95 / p99 (ms) | 0.043 / 0.056 | 0.039 / 0.056 |
| CPU visibility candidates / rejected | 87,736 / 36,651 | 87,252 / 33,376 |
| Streaming request queue peak | 2 | 2 |
| Resident asset bytes peak | 9,285,688 | 9,285,688 |
| Newly admitted / deferred prefetch starts | 0 / 0 | 0 / 0 |

**Interpretation:** the CPU visibility path ran and reported rejection
counts; this is not proof of fewer native mesh draw calls or higher FPS.
The small scene triggered no new prefetch starts during the measured
window, so the budgeter's *runtime-pressure effectiveness remains
untested* outside its deterministic C++ tests. The providers were run
separately under an evolving development workspace; they are **not**
identical frame-by-frame workload comparisons or production parity proof.
An initial Vulkan run had only 980 profiled frames and did not pass;
the repeat above passed all 1,000.

## Production exit criteria, remaining phases

1. **P0.1 FrameQoS:** add retained GPU draw and upload counters, real
   per-provider memory measurements, streaming IO bytes and AI/physics
   scheduling cost; agree explicit p95/p99 threshold and QA fixture.
2. **P0.2 StreamBudgeter:** unify cell decode, asset prefetch,
   GPU upload, HLOD and collider resident-hard-priority policy while
   preserving one authoritatively owned engine frame clock. Track
   cancellation/stale requests across teleport and scene reload.
3. **P0.3 GPU VisibilityPass:** add conservative Hi-Z depth pyramid and
   temporal occlusion in D3D12 and Vulkan Render Graph, acquire
   correct per-mesh world bounds, avoid false culling during camera cuts
   and motion, and measure net GPU/CPU benefit on identical scenes.
4. **P0.4 QA:** 1,000+ whole Night City frames on both backends, route
   walkthrough with moving physics objects and rich assets,
   no lost objects or collider gaps, p50/p95/p99 + RSS/VRAM and stable
   GPU readback. Existing known D3D12 V8/JSON crash remains a blocker.

## Commands

```powershell
cd C:\Users\Kayla\Documents\NorthStar\NorthStarCpp
cmake --build out/build --target northstarcpp_frame_qos_visibility_smoke northstarcpp_frame_profiler_smoke -j 2
ctest --test-dir out/build -R "^northstarcpp_(frame_qos_visibility|frame_profiler)$" --output-on-failure
cmake --build out/build --target northstarcpp_player northstarcpp_editor_qt -j 2
```

No proprietary GTA V code, classes, shaders or assets were copied.
No production binary was replaced, and no commit/push was performed.

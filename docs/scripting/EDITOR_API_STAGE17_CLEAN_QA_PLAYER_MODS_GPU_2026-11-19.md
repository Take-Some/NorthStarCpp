# NorthStarCpp Stage 17 — Editor Transactions, Player Mods, Clean Builds, GPU QA

Date: 2026-11-19. Compiler: GNU GCC / MinGW 16.2.0 (Ninja).
Repository: `C:\Users\Kayla\Documents\NorthStar\NorthStarCpp`.
Working tree is **not committed or pushed**; production distribution binaries were not replaced.

## Code changes

### P0: GUI acceptance

- Fixed opaque ECS component type/version migration in `qt_editor_window.cpp`: native `remove_component + create_component` in **one** atomic Commands batch. This fixes the original clean Qt Editor `--smoke` failure `raw ECS component dialog failed`.
- Added targeted acceptance in `qt_editor_window_smoke.cpp`:
  1. `apply_collider_document` with a real authored Collider configuration and Undo/Redo.
  2. `apply_player_blueprint_document` authoring, scope isolation (unrelated actor mutation is rejected without advancing revision), and Undo.
  3. Interleaved XML `.ymat` transaction + Scene rename with Ctrl+Z/Ctrl+Y ordering and original bytes restored.
- Targeted GUI acceptance and the existing full Qt `--smoke` now pass.
- This QA test does not claim to exercise a **two-Pawn auto-possess GUI switch** end to end; that remains for a dedicated scripted test.
- Existing Qt `--player-check` still crashes with Windows exit `3221226356` (0xC0000374), whereas invoking the clean Player binary directly with `--check-scene` exits 0. Investigation of Qt child process / heap failure remains open.
- `QFileSystemWatcher` warnings on deleted temporary QA directories occur during Qt smoke teardown; do not interpret them as healthy production watcher behavior.

### P1: multi-instance transactional files

- Extended `tests/editor_asset_transactions_smoke.cpp` to instantiate **two** `EditorAssetTransactions` instances on the same native `.nvehicle` file:
  - stale SHA-256 CAS writes rejected;
  - later Editor's Undo must execute before earlier Editor's Undo;
  - interleaved Undo and Redo preserve byte revisions;
  - an out-of-band external edit blocks Undo, even when given the latest revision.
- Independent QA-linked executable `out/qa/stage17_asset_transactions_smoke.exe` passed.
- This is a service-level multi-editor simulation, **not** two real Qt Editor processes. Process contention, cross-process Undo history and crash recovery remain to be tested.

### P2: real Player JavaScript Mod Host

- New `player_mod_manifest.hpp` accepts optional project VFS `scripts/player_mods/index.json` (schema `northstar.player.mods.v1`), explicit IDs/dependencies, enabled, `game.scene.read`, `game.input.read`. It disallows `engine.editor.*` and unsupported write grants.
- Player's existing `window_app_state.hpp`, `window_runtime_script_lifecycle.inc` and `window_runtime_frame_loop.inc` now own a separate `player_mods::PlayerModHost`, mount project VFS, reconcile at startup and 500 ms development file poll, emit `northstar.player.update`, revoke on project script shutdown. Independent mod errors do not suspend the primary `scripts/main.js`.
- Read-only bindings `engine.game.getControlledActor()` and `engine.game.getMoveAxes()` are enabled **only** with matching permission. Gameplay mutation deliberately remains disabled until a safe world Commands API exists.
- Mod hot-reload logs elapsed time in `duration_ms`; shutdown logs event delivery/rejection counts.
- Real Player `--runtime-init-smoke` on QA project: `updated=1 installed=1 rejected=0`, V8 15.8.62, startup READY, exit0.
- Real interactive QA runtime with an invalid script injected and then repaired:
  - initial mod load: 23.098 ms;
  - invalid syntax was rejected while the Player continued;
  - valid reload: 4.033 ms;
  - 348 `northstar.player.update` events delivered, 0 rejected; process exit0.
- Individual V8 heap size is **not** available from current provider ABI; Windows Working Set sample range ~96–589 MiB is process-wide memory, not V8 heap.

### P2: frame profiler

- `FrameProfiler::fps_statistics()` now reports average FPS and `1% low` defined as inverse of the average interval across the slowest 1% of frames.
- `NORTHSTARCPP_PROFILE_WARMUP_FRAMES` permits excluding startup / first-frame stutters from the benchmark sample. Unit QA in `tests/frame_profiler_smoke.cpp` passes.
- This is an opt-in QA metric, not a renderer GPU timestamp. GPU timestamp availability is reported separately and was **false** in these runs.

## Isolated clean build

Configured using a separate, officially supported CI exception:

```
cmake -S . -B out/qa/stage17-clean -G Ninja -DCMAKE_BUILD_TYPE=Release ^
 -DNORTHSTARCPP_ALLOW_NONCANONICAL_BUILD=ON ^
 -DCMAKE_C_COMPILER=C:/msys64/mingw64/bin/gcc.exe ^
 -DCMAKE_CXX_COMPILER=C:/msys64/mingw64/bin/g++.exe ^
 -DNORTHSTARCPP_V8_SIDECAR=ON ^
 -DNORTHSTARCPP_V8_SIDECAR_ARCHIVE=C:/Users/Kayla/Documents/NorthStar/NorthStarCpp/out/v8-win64-rel-15.8.62.zip
cmake --build out/qa/stage17-clean --target northstarcpp_player northstarcpp_editor_qt --parallel 4
```

Both `northstarcpp_player.exe` and `northstarcpp_editor_qt.exe` compiled and linked successfully with GCC, including D3D12/Vulkan/Jolt/FLECS/V8 sidecar provider targets. The initial clean Editor build found and fixed a missing `editor_scene_data_api.hpp` include in `qt_editor_script_bindings.cpp`.

## QA acceptance

| Test | Result |
|---|---|
| `northstarcpp_editor_qt.exe --smoke` | PASS (includes Stage 17 composite and mixed Undo tests) |
| `--editor-script-console-smoke` | PASS |
| `--place-actors-smoke` | PASS |
| Qt Editor `--gpu-smoke`, D3D12 | PASS |
| Qt Editor `--gpu-smoke`, `NORTHSTARCPP_RENDER_PROVIDER=vulkan` | PASS |
| Player `--check-scene`, D3D12 | PASS (selected d3d12, no WARP) |
| Player `--check-scene`, Vulkan | PASS (selected vulkan 0.1.0, no WARP) |
| Player `--runtime-init-smoke`, actual VFS mod | PASS |
| Player interactive D3D12 with invalid/valid mod reload | PASS |
| Player interactive Vulkan with an active mod | PASS (420 events, 0 rejected, exit0) |
| `frame_profiler_smoke` | PASS |
| `editor_asset_transactions_smoke` | PASS |
| Engine API CTest | 8/8 PASS |
| `git diff --check` changed Stage 17 sources | PASS |
| Qt Editor `--player-check` | **FAIL 0xC0000374** — unresolved |

## Runtime performance (QA test, not representative of actual games)

QA data root: `out/qa/stage17-gameplay-fixture`; empty/simple scene, single active JavaScript mod, no first 20 warmup frames. Game window closed using WM_CLOSE for the exact QA PID.

| Metric | D3D12 | Vulkan |
|---|---:|---:|
| Profile samples | 328 | 400 |
| Mean FPS | 39.9853 | 39.9079 |
| 1% low FPS | 27.9234 | 23.3857 |
| Frame interval p95 (ms) | 33.52755 | 32.07421 |
| Frame interval p99 (ms) | 35.03134 | 37.46000 |
| CPU frame wall p95 (ms) | 2.51127 | 8.56636 |
| GPU timestamps | Unavailable | Unavailable |

These two runs are **not an A/B controlled study**: D3D12 run included invalid-mod hot reload; Vulkan run did not. Do not use this data to claim Vulkan/D3D12 performance parity or real game improvement.

Logs and JSON:
- `out/qa/stage17_hot_reload_d3d12.log`
- `out/qa/stage17_profile_d3d12.json`
- `out/qa/stage17_gameplay_vulkan.log`
- `out/qa/stage17_profile_vulkan.json`

## Remaining production gates

1. Dedicated GUI switch between two actual Player Blueprint Pawns with auto-possess and Collider generation + user input; test Undo/Redo and rig/camera behavior.
2. Diagnose `Qt Editor --player-check` 0xC0000374 child-process/heap crash.
3. Enable and compare hardware GPU timestamps via D3D12/Vulkan timing provider ABIs.
4. Add provider-native V8 heap statistics and isolate mod reload memory regression.
5. Run controlled same-scene A/B baselines, active mods, stress/reload/disable cycles, p95/p99 memory and GPU, and full real production scenes (e.g. KaylaNightCity).
6. Commit/push only upon explicit user request. Keep unrelated working tree modifications intact.

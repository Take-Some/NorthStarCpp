# CEF final GPU capture + timestamp acceptance — 2026-11-20

## Scope
A **developer-only**, explicitly enabled, screen-space `engine.ui` capture in the real NorthStar GPU Player. Qt Editor docks are unchanged; CEF remains a game UI provider. Existing D3D12/Vulkan capture ABIs are reused, without replacing their renderer implementations.

## Code changes
- `engine/northstarcpp/modules/editor/window_ui_gpu_capture_bmp.hpp`: strict-size, top-down RGBA8 to Windows bottom-up BGRA 32-bit BMP writer, existing output directory required.
- `window_runtime_frame_loop.inc`: `NORTHSTARCPP_QA_UI_GPU_CAPTURE_BMP` opt-in. After the CEF modal UI has been present for 120 script UI frames, request exactly one GPU capture, poll **after** `graphics->draw()`, save it once, log exact path and dimensions. No capture in packaged mode; no regular-frame blocking.
- `window_app_state.hpp` and `window_app_internal.hpp`: QA state, include.
- `tools/qa/verify_cef_gpu_readback.py`: dependency-free pixel acceptance from genuine frame readbacks (signature/dimensions, opaque CEF HTML background, scene visibility under translucent CEF overlay, changed-pixel fractions).
- QA project is a **copy** of `out/qa/stage18-controlled-game-scene`, in `out/qa/cef-player-input-20261120`. Main fixture: `assets/ui/cef_controls_smoke.html`. Its original opaque source is preserved as `cef_controls_smoke_opaque.html`, and active QA fixture uses `background:rgba(24,33,50,0.35)` to expose 3D geometry through Chromium.

## GPU readback results
All four ordinary GPU capture launches (opaque/translucent on both backends) used `out/build/northstarcpp_player_cef_qa.exe` and finished 1000 rendered frames with exit 0. The **running** `out/build/northstarcpp_player.exe` was not overwritten; QA Player was independently relinked from the latest compiled objects.

| Criterion | D3D12 | Vulkan |
|---|---|---|
| Final scene capture | PASS | PASS |
| Resolution | 1434×831 | 1434×831 |
| Opaque HTML background pixel | (24,33,50) | (24,33,50) |
| 3D world visible through translucent HTML | PASS | PASS |
| Lower frame changed-pixel fraction, opaque → translucent | 0.902 | 0.902 |
| QA exit | 0 | 0 |

Pixel tests: `python tools/qa/verify_cef_gpu_readback.py out/qa/cef-player-input-20261120` → **PASS D3D12, PASS Vulkan**.

Captured screenshots, all under the QA scene directory:
- `final_frame_d3d12.bmp`
- `final_frame_vulkan.bmp`
- `final_translucent_d3d12.bmp`
- `final_translucent_vulkan.bmp`

**Visual finding:** Both GPU readbacks show HTML form controls and 3D world through translucent HTML. The world lighting is significantly darker on Vulkan, and the Vulkan screenshot has a darker bottom band. Treat D3D12/Vulkan world/PostFX visual parity as **not achieved**; identical opaque form screenshot hashes do not imply renderer scene parity because the opaque CEF layer hides the world.

## Hardware GPU timestamps

QA Player environment:
- `NORTHSTARCPP_PROFILE_FRAMES=1000`
- `NORTHSTARCPP_PROFILE_AUTOSTOP=1`
- `NORTHSTARCPP_PROFILE_GPU_TIMESTAMPS=1`
- CEF explicit developer-preview selection, D3D12 or Vulkan provider.

| Metric | D3D12 | Vulkan |
|---|---:|---:|
| GPU samples / rendered frames | 1000 / 1000 | 999 / 1000 |
| Total GPU frame p50 | 6.509 ms | 3.074 ms |
| Total GPU frame p95 | 8.704 ms | 9.170 ms |
| Total GPU frame p99 | 8.974 ms | 10.588 ms |
| Process exit | 0 | 0 |

Logs: `qa_timestamps_d3d12.log`, `qa_timestamps_vulkan.log`.

These are **total GPU frame statistics**, not isolated Chromium compositor costs or an A/B benchmark. They do not establish D3D12/Vulkan relative performance, because workload and external desktop/driver load were not controlled. The 999 Vulkan samples reflect timestamp availability at profiling time, not missing scene frames.

## Remaining production gates
1. **Qt Editor PIE GUI**: drive true Play/Pause/Resume/Eject, HWND focus changes, mouse capture, Alt+Tab, keyboard and shortcuts, restart browser processes safely. Win32 cross-process **non-Qt test host** passed in the earlier QA report; this is not the final Qt GUI acceptance.
2. **Windows IME**: UTF-16 surrogate pairs, composition under Windows IME, candidate window alignment, focus and language-switch behavior. Existing CEF IME preedit/commit smoke is not sufficient.
3. **Security**: no verified CEF sandbox in the current toolchain. `NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW=1` is development-only; remote/untrusted pages and file imports are not approved.
4. **GPU zero-copy**: `on_accelerated_paint` shared handles need an owned-resource import/copy and proper D3D12/Vulkan lifetime/fence synchronization. The production zero-copy path is not implemented.
5. **Visual parity and perf**: investigate Vulkan scene lighting/bottom-band difference, GPU readback correctness for resize/DPI, and run controlled UI-on/UI-off A/B GPU timestamps with dedicated HUD timing.
6. **Mesh integrity**: original RustSea QA project logs invalid asset warnings. They do not block CEF capture but remain world-level asset QA issues.

## Release statement
**PASS**: CEF final GPU composition and readback on D3D12/Vulkan, and hardware total-frame GPU timestamps. **NOT YET CERTIFIED**: full actual Qt PIE acceptance, IME, sandbox, zero-copy GPU interop, full renderer visual parity, controlled performance comparison, and production packaging.

No commit, push, process termination, or production `dist` replacement was performed.

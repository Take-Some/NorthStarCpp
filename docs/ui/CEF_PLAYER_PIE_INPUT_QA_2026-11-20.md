# CEF GPU Player / embedded PIE input QA — 2026-11-20

## Objective and ownership

Keep all Qt Editor docks and tools intact. CEF is the **game UI provider** behind the existing `engine.ui` C++/V8 contract, not a replacement for the Qt development shell. This QA checks the integration gap between CEF's isolated OSR tests and the real Player/embedded Player runtime. It does **not** certify production release.

## Changes

- `modules/viewport/viewport.hpp`, `viewport.cpp`: added the provider-neutral `Viewport::ui_captures_gameplay_input()` query over the current script UI document.
- `modules/editor/window_runtime_fps_bridge.inc`: FPS mouse capture and gameplay focus restoration refuse to activate while `capture_input` is enabled on the UI document.
- `modules/editor/window_runtime_frame_loop.inc`: reconcile cursor capture each Player frame after UI/V8 updates, clear held gameplay keys via `WM_KILLFOCUS` when a modal menu opens, re-enable gameplay input only when the game is foreground and the UI closes.
- `modules/editor/window_runtime_win32_messages.inc`: the standalone Player's parent HWND routes modal key down/up, translated characters, and mouse wheel to `engine.ui` instead of the gameplay input provider. PIE exit takes priority over game UI.
- `modules/editor/window_runtime_win32_viewport.inc`: the GPU child HWND routes wheel events to the UI provider, prevents modal keys from leaking into gameplay, and forwards PIE host shortcuts to the owning Player HWND. Focus activation no longer incorrectly re-enables gameplay input while a modal UI is active.
- `tools/qa/cef_embedded_player_smoke.py`: disposable Win32 cross-process parent for running a **real embedded GPU Player** with an isolated QA project. No desktop input synthesis or mutation of the user's Qt Editor.

## Reproducible test fixture

The original `out/qa/stage18-controlled-game-scene` (*The Rust Sea*) was copied, **not modified**, to:

`out/qa/cef-player-input-20261120/`

The QA copy uses `assets/ui/cef_controls_smoke.html` and a replacement `assets/scripts/main.js` which mounts a full-screen `UI.loadHtmlAsset(..., {captureInput:true, css:false})` from `ui.update`. It logs the renderer provider and `htmlPanel` `onChange` events through the existing V8 `Logger`.

The pre-existing `out/build/northstarcpp_player.exe` was **running**, and Win32 refused a second link over it. Compiling the changed Player objects and static libraries succeeded. A separate QA executable was linked from the same updated object files:

`out/build/northstarcpp_player_cef_qa.exe`

No running Player process was stopped, no production `dist` executable was replaced, and no git commit/push was performed.

## GPU Player acceptance results

| Run | Renderer | Form mounted | Frames | Exit | UI change events | Frame interval p50 / p95 |
|---|---|---|---:|---:|---|---|
| Standalone Player | D3D12 requested by environment | Yes | 1000 | 0 | None recorded | 30.82 / 32.00 ms |
| Standalone Player | Vulkan, confirmed by V8 | Yes | 1000 | 0 | 6 range changes | 30.65 / 32.23 ms |
| Cross-process embedded Player | D3D12, confirmed by V8 | Yes | 1000 | 0 | 40 changes: radio/range/number/multi-select | 30.59 / 110.33 ms |
| Cross-process embedded Player | Vulkan, confirmed by V8 | Yes | 1000 | 0 | None recorded | 30.71 / 32.08 ms |

**Interpretation:** All four runs completed without fatal errors. The successful mounted UI messages came from the real project V8 runtime, not the standalone CEF demo. In the standalone Vulkan and embedded D3D12 runs, `onChange` events completed the DOM → CEF → C++ `ui.event` → V8 script path.

The input actions producing these events were not injected by the test harness, so these logs are integration observations, **not an automated deterministic GUI interaction suite**. The QA parent is a Win32 test window rather than the actual Qt Editor; actual Qt chrome/Gizmo/Outliner focus remains unverified.

Every run emitted 23 invalid/unsupported mesh-asset warnings from the copied RustSea source. They are not CEF failures but still prevent declaring a warning-free game scene. No `[ERROR]` or `[FATAL]` log records were found.

All runs had `gpu_timestamps=false` / `gpu_samples=0`. Frame intervals are a *non-controlled* QA environment measurement, **not a renderer performance comparison**: concurrent desktop workloads, active foreground windows and device presentation may affect the numbers.

## Unit/integration regression

- `ctest --test-dir out/cef-gcc --output-on-failure -R northstarcpp_cef`: **5/5 PASS** (includes CEF HTML/checkbox/radio/range/select IPC).
- `node tests/ui_html_asset_smoke.cjs`: **PASS**.
- `out/cef-gcc/ui_capture_routing_smoke.exe`: **PASS**.
- `git diff --check` on the Player/Viewport source touched by this QA: **PASS**.
- Isolated rebuilt QA Player and embedded test executable: **PASS**.

## Still blocked / not certified

1. **Full Qt GUI PIE acceptance**: launch from the Editor's real Play command, switch between editor/game focus, run Pause/Resume/Eject, close/reopen repeated sessions, verify clipboard and selection state.
2. **Win32 keyboard/IME**: high/low surrogate UTF-16 pairs, preedit/candidate positioning, real OS IME selection, Alt+Tab, gamepad/UI focus, keyboard auto-repeat and right-click pointer routing require interactive capture. The current WM_CHAR bridge still ignores surrogate code units.
3. **UI pixel correctness and A/B performance**: obtain GPU readback of the actual game HUD and verify alpha blending, popup occlusion, resize/DPI and color correctness separately on D3D12 and Vulkan. Enable GPU timestamp collection and a controlled identical-scene baseline.
4. **CEF production security**: current CEF 150 build is an **unsandboxed development preview** gated by `NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW=1`. Remote untrusted content and file-picker-to-VFS integration remain unsupported. GPU zero-copy interop and explicit lifetime/fence synchronization are also not implemented.
5. **Stress and lifecycle**: automated Editor+embedded Player repeated open/close, leak sampling, crash dumps and recovery from browser renderer termination.

## Conclusion

The `Qt Editor = development shell`, `CEF = game UI` architecture remains appropriate. **CEF now runs as an engine.ui-backed HTML input page inside both standalone and cross-process embedded GPU Player on D3D12 and Vulkan.** This is a real Player integration milestone but **not yet final production/UI/IME acceptance**.

The original developer workspace contained many unrelated local modifications and file deletions; this QA intentionally leaves them untouched. No commit, push or production distribution replacement was performed.

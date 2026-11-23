# NorthStarCpp — CEF Player/Qt World Outliner integration (2026-11-20)

## Implemented and verified

- Optional provider-neutral `NorthStarUIFrameApi` (ABI 6) exposes the monotonically increasing OSR frame serial. CEF increments it when Chromium paints or the surface is invalidated by resize.
- `viewport_state.inc` keeps pumping CEF every frame but skips unnecessary CPU RGBA copies and `set_rgba` GPU uploads when frame serial, dimensions and UI document are unchanged. No measured FPS gain is claimed.
- Qt `NativeUIPreview` uses the serial to avoid unnecessary QWidget repaint requests.
- CEF browser dependencies are loaded from the provider directory via `LoadLibraryExW`, fixing real Qt Editor loading from a different working directory.
- The Qt Editor World Outliner has an optional **CEF** toggle. Chromium renders a bounded HTML/CSS projection of the existing Qt actor tree; selection flows back to the same actor-selection/Inspector handlers. Native Qt Outliner remains available as fallback. Visible projection is capped at 256 rows for now; no duplicate scene ownership was introduced.
- CEF pointer hit testing now estimates normal-flow child rectangles from parent padding/gap and preceding siblings when x/y are omitted. This is a stopgap, not pixel-exact DOM geometry; scrolling/advanced CSS require browser geometry synchronization.
- Nested Chromium message-loop entry is coalesced. Reentrant resize requests are deferred to the outer event pump, avoiding recursive `WasResized`.
- Development build linked: `ninja -C out/build northstarcpp_editor_qt.exe` PASS, and rebuilt `out/build/northstarcpp_player.exe`. The build pipeline also published a *local* shared NSP under `out/build/archive`; production dist was not replaced.
- Real Qt Editor: `--cef-outliner-smoke` with CEF env PASS; selected actor from actual Chromium HTML and verified authoritative Qt selection, panel screenshot, and Qt↔CEF context reuse. Screenshot in `out/build/out/qa/cef-player-20261120/cef_world_outliner_gui.png`.
- Standalone CEF CTest: **5/5 PASS**, including HTML/CSS, OSR and multicontext. Frame serial paint/CSS/resize tests PASS.
- Full Player sample: `northstarcpp_fps_ui` PASS with CEF provider explicitly selected, D3D12 WARP. This is *not* a real-hardware or zero-copy acceptance.
- Existing real Player interaction test with native provider PASS after correcting legacy test script names to canonical `engine.storage.saves` and `engine.audio.playback`.

## Current blocker

**CEF Player live input is not production-accepted.** The same `northstarcpp_ui_interaction_runtime` test with CEF still fails: actor button press reaches CEF (`focus` IPC observed), but the expected `ui_click` marker is not emitted. Trace runs found an intermittently unavailable browser/context on mouse-up after pointer-down, and initialization times vary under WARP. Therefore full click/release, text input, UI action, and frame-present equivalence are NOT proven with CEF. Do not report this test as PASS. A future acceptance must verify browser lifetime, input events and layout geometry under actual GPU Player, with capture and precise timing.

## Remaining production blockers

CEF sandboxed subprocess deployment, D3D12/Vulkan zero-copy GPU composition and fences, complete real Windows IME, GPU-device-loss testing, long multicontext soak/heap leak checks, and other Qt panels (Details, Content Browser, etc.) are still pending.

## QA commands

```powershell
ctest --test-dir out/cef-gcc --output-on-failure -R northstarcpp_cef
$env:NORTHSTARCPP_UI_PROVIDER = "cef"
$env:NORTHSTARCPP_UI_PLUGIN = (Resolve-Path "out/cef-gcc/cef_runtime/ui_cef.dll").Path
$env:NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW = "1"
out/build/northstarcpp_editor_qt.exe --cef-outliner-smoke
ctest --test-dir out/build --output-on-failure -R "^northstarcpp_fps_ui$"
# Still failing under CEF; kept as regression gate, not included in acceptance:
ctest --test-dir out/build --output-on-failure -R "^northstarcpp_ui_interaction_runtime$"
```

All changes remain in the local working repository. No commit, push, or production deployment.
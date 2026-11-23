# NorthStarCpp CEF 150 — development integration / production gap
Date: 2026-11-20. Workspace: C:\Users\Kayla\Documents\NorthStar\NorthStarCpp.

## Confirmed

CEF remains an optional `engine.ui` provider exposing UI ABI 1, raster ABI 2 and input ABI 3, not a duplicate engine UI core. The GNU/MinGW C ABI provider uses `sdk/vendor/cef150`, `ui_cef.dll` and `northstarcpp_cef_subprocess.exe`. The native provider is not replaced.

### Multi-context and process lifetime
- A process-global `Runtime` owns `CefInitialize`, `CefShutdown` and CEF app handlers; each independent `Context` owns its logical DOM tree, CEF browser, client/render/load/lifespan handlers and OSR pixels.
- A and B can render different resolutions simultaneously, receive separate events; A can close while B continues; C can reopen and close while B is still running. After the last context closes, CEF shuts down and any attempt to reinitialize returns a non-success result (CEF process-lifetime restriction).
- Closed context pixel buffers/DOM/events are released immediately. Retired callback owners survive until final `CefShutdown`, avoiding dangling pointers from late browser callbacks.
- A provider-specific `cef_runtime/cef_user_data` root is used instead of CEF's default shared profile.
- After successful initialization, `ui_cef.dll` and `libcef.dll` remain mapped until process exit. The engine is not allowed to unload/reinitialize CEF repeatedly within a single process.
- Opt-in teardown diagnostics: `NORTHSTARCPP_CEF_TRACE_LIFECYCLE=1`.

### IME and text
- CEF off-screen input receives size-tagged key events.
- UTF-8 preedit/cancel is converted to UTF-16 and routed to CEF's composition APIs.
- `ime_commit_text` in the staged CEF 150 GNU preview did not trigger a DOM change in headless testing. The provider commits OS-supplied UTF-16 via a single `KEYEVENT_CHAR` sequence after canceling transient preedit. Unicode round-trip and preservation of the current input value are tested, but candidate windows and full IME lifecycle are not.

### Raster path
- Chromium OSR BGRA premultiplied pixels are converted to straight RGBA8 on paint; repeat raster reads use row copies.
- The same common ABI supports the existing viewport GPU-upload compositor. Direct D3D12/Vulkan GPU shared-texture import/ownership/fence integration has NOT been completed or certified.

## QA evidence

| Check | Result |
|---|---|
| `ninja -C out/cef-gcc` CEF provider and test target | PASS |
| `ctest --test-dir out/cef-gcc --output-on-failure -R northstarcpp_cef` | 3/3 PASS |
| `northstarcpp_cef_osr` standalone Chromium paint and click | PASS |
| `northstarcpp_cef_multicontext` A+B then C+B, independent events, fail-after-final-shutdown | PASS |
| `northstarcpp_cef_demo_headless` click, two keyboard characters, Unicode IME commit, framebuffer | PASS |
| 50 repeated multi-context processes after DLL-lifetime and cache-root changes | 50/50 PASS |
| Further 30 repeated multi-context processes after final test addition | 30/30 PASS |
| CEF preflight for dev build | `ready_for_build=true`, `ready_for_production=false` |
| CMake with `NORTHSTARCPP_CEF_REQUIRE_SANDBOX=ON` | Refuses configuration as designed |
| CMake with `NORTHSTARCPP_CEF_REQUIRE_GPU_ZERO_COPY=ON` | Refuses configuration as designed |

**Important stability qualification:** earlier builds reproduced intermittent process access violations `0xC0000005` during multi-browser shutdown. Pinning modules, keeping retired callback owners alive and configuring a unique CEF profile have improved measured repeatability, but crash-dump root cause, leak checks, randomized stress and long-duration soak are not yet complete. The latest 80 combined runs do not prove zero remaining crashes.

## Production blockers (do not claim complete parity)

1. **Sandbox (P0).** This SDK does not provide an available validated sandbox helper/static library for the GNU CEF C API provider; `libcef.dll` does not export `cef_sandbox_info_create`. Current development UI is explicitly unsandboxed. No remote or untrusted pages are permitted. Release requires compatible Windows sandbox helper integration and an actual restricted subprocess validation.
2. **GPU zero-copy (P0).** CEF's Windows accelerated-paint handle is callback-scoped and is not safe to publish by pointer. Add an adapter-aware engine-owned texture copy and sync/fence protocol, then D3D12/Vulkan imports on real hardware. Both backends must pass identical-image, alpha, resize, device-loss and performance QA.
3. **Full IME (P1).** Complete real Windows IME candidate windows, preedit visualization, selection/replacement ranges, surrogate pairs, RTL/complex scripts, and Editor Qt input methods with automated and human visual QA.
4. **Lifecycle (P0).** Long-run randomized create/destroy, leak/fence analysis and crash-dump capture; design an engine-scoped lifetime service for reopening CEF after the last UI window without calling `CefInitialize` twice.
5. **Real Player/Editor GPU QA (P0).** Start the same project with native and CEF provider on D3D12 and Vulkan, compare visuals and FPS/frame-time, GPU uploads, device loss and hot reload. This is not covered by the isolated Win32 smoke.
6. **Distribution (P0).** Signed/verified CEF artifacts and correct legal notices, locale/resources staging and sandbox subprocess paths; never ship debug opt-in/no-sandbox settings silently.

## Launch / test

From the repository root:

`powershell -ExecutionPolicy Bypass -File engine/northstarcpp/modules/ui/cef/run_demo.ps1 -Headless -OpenCapture`

`ctest --test-dir out/cef-gcc --output-on-failure -R northstarcpp_cef`

Demo output and screenshot remain local to `out/cef-gcc/cef_runtime`. Production `dist` was not touched and no Git commit or push was performed.

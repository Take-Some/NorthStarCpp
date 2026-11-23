# NorthStarCpp: Chromium Embedded Framework UI provider

**Status: working Windows x64 GCC/MinGW developer preview (CEF 150).**

This implementation is **another engine.ui provider**, not a new UI engine.
It exports `northstar_module_query` with the same public contracts as
`engine.ui.native`:

| Public contract | CEF implementation |
|---|---|
| `NORTHSTARCPP_UI_ABI` (1) | Element tree, properties, resize, callback queue |
| `NORTHSTARCPP_UI_RASTER_ABI` (2) | Chromium OSR framebuffer in straight-alpha RGBA8 |
| `NORTHSTARCPP_UI_INPUT_ABI` (3) | Mouse, keyboard, wheel, focus, Unicode IME commit and preedit bridge |
| `NORTHSTAR_UI_RASTER_LAYERS_MODULE_ABI` | Not yet implemented |
| `render()` native GPU texture | Unsupported; use the existing renderer's raster-upload path |

The build targets use CEF's **C API** and GNU GCC/MinGW-w64 only. They do not
link the MSVC-only `libcef_dll_wrapper`. The obsolete C++-wrapper prototype
(`cef_provider.cpp`, `cef_subprocess.cpp`) is intentionally excluded.

## Actual SDK and runtime

This workspace has a compatible CEF 150 SDK under:

```text
sdk/vendor/cef150/
  include/capi/
  Release/libcef.dll
  Resources/
```

The isolated CEF build and staged runtime are located at:

```text
out/cef-gcc/cef_runtime/
  ui_cef.dll
  northstarcpp_cef_subprocess.exe
  northstarcpp_cef_smoke.exe
  northstarcpp_cef_multicontext_smoke.exe
  northstarcpp_cef_demo.exe
  libcef.dll
  icudtl.dat
  resources.pak
  locales/
  ... Chromium runtime dependencies ...
```

CEF runtime distribution is **not** checked into Git.

## Build and test (GNU GCC)

From the NorthStarCpp repository root in PowerShell:

```powershell
cmake -S engine/northstarcpp/modules/ui/cef -B out/cef-gcc -G Ninja `
  -DCMAKE_C_COMPILER=C:/msys64/mingw64/bin/gcc.exe `
  -DCMAKE_CXX_COMPILER=C:/msys64/mingw64/bin/g++.exe `
  -DNORTHSTARCPP_CEF_ROOT="$PWD/sdk/vendor/cef150" `
  -DNORTHSTARCPP_CEF_BUILD_SMOKE=ON `
  -DNORTHSTARCPP_CEF_BUILD_DEMO=ON `
  -DNORTHSTARCPP_CEF_RUN_UNSANDBOXED_SMOKE=ON

cmake --build out/cef-gcc --parallel
ctest --test-dir out/cef-gcc --output-on-failure -R northstarcpp_cef
```

`NORTHSTARCPP_CEF_RUN_UNSANDBOXED_SMOKE` enables only the local explicitly
opted-in smoke tests; leave it OFF for other builds.

## Launch the visual demonstration

Use the helper from the repository root:

```powershell
powershell -ExecutionPolicy Bypass -File `
  engine/northstarcpp/modules/ui/cef/run_demo.ps1
```

The demo creates a real native Win32 window but **Chromium renders all UI
elements offscreen**, and the host presents the returned RGBA frame. Click
`SEND JS EVENT`, enter text in the Chromium input, or use `RESET`.
The native host uses only the common engine.ui module ABI. JavaScript
events cross the dedicated renderer process through `northstar.ui.event`
to a C++ `NorthStarUIEventCallback`.

For an automatic proof of OSR painting, a Chromium click, two consecutive
input characters with preserved focus, Unicode IME commit, and a framebuffer capture:

```powershell
powershell -ExecutionPolicy Bypass -File `
  engine/northstarcpp/modules/ui/cef/run_demo.ps1 -Headless -OpenCapture
```

The capture is written to:
`out/cef-gcc/cef_runtime/northstar_cef_demo.bmp`
(and `northstar_cef_demo.png` for the run inspected during QA).

The three native CTest targets now pass: `northstarcpp_cef_osr`,
`northstarcpp_cef_multicontext`, and `northstarcpp_cef_demo_headless`.

The multicontext smoke creates A+B, closes A, creates and closes C while B
is alive, then verifies B still receives clicks. It also asserts that the
provider refuses to reinitialize CEF after the final context shutdown.
Earlier multi-context stress runs exposed intermittent Windows
`0xC0000005` failures. The runtime now retains closed context handlers
until shutdown, gives CEF its own cache root, and pins CEF/provider DLLs
through process exit. 50 consecutive multi-browser launches passed after
the process-lifetime pinning change; this is NOT production soak acceptance.

## Selecting CEF in the engine

The core `Module` host already supports explicit provider selection:

```powershell
$env:NORTHSTARCPP_UI_PROVIDER = 'cef'
$env:NORTHSTARCPP_UI_PLUGIN = (Resolve-Path 'out/cef-gcc/cef_runtime/ui_cef.dll').Path
$env:NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW = '1'
# Launch your existing development Editor or Player from the same session.
```

Alternatively use `run_demo.ps1 -EngineExecutable <absolute-path>`.
This leaves the selected provider scoped to the launched development process.

`engine.ui.native` remains available unchanged. The shared NUI v3 asset
`resources/sharedAssets/ui/provider_demo.nui` is backend independent and
can be opened through the editor/asset UI pipeline. The standalone demo
constructs its own equivalent test tree through the **same C ABI**, without
introducing a second persisted UI format.

The Qt preview now pumps the CEF context at a steady cadence, resizes only
when dimensions/DPI change and replaces logical UI trees without creating
another Chromium process. The main viewport's existing raster-backed UI
compositor can upload these RGBA pixels for D3D12/Vulkan; direct GPU texture
sharing is not claimed.

## Architecture / reliability

- `cef_provider_capi.cpp` owns the browser/UI process, OSR paint, provider
  element tree, event queue, properties and the public engine.ui ABI.
- `cef_subprocess_capi.cpp` only runs the Chromium subprocess and installs
  `northstarSend` in the renderer's V8 context; it is not another engine runtime.
- `cef_demo.cpp` is an independent Win32 visual QA host, not a production
  renderer. The native engine remains responsible for D3D12/Vulkan composition.
- BGRA premultiplied pixels from Chromium are converted to straight-alpha
  RGBA8 on `OnPaint`, **once per new frame**. Repeated raster reads then copy
  rows without full per-pixel reconversion.
- A text/value-only change patches its DOM node instead of replacing all of
  `innerHTML`; input values are also mirrored back to the provider model.
- The cross-process event bridge validates origin (renderer/main frame),
  message type, target, lengths and bounded queue capacity before exposing it
  as a `NorthStarUIEvent`.
- Browser input events use the CEF C-API `cef_key_event_t.size` field as
  required, including `KEYEVENT_CHAR` and editable-field focus.

## Independent context lifecycle and runtime ownership

- The global runtime owns `CefInitialize`, `CefShutdown`, `CefApp` and
  browser-process callbacks. Each UI Context owns its browser, event
  queue, DOM and raster buffer. The first and later browser instances
  must be initialized and pumped on the same CEF UI thread.
- Once a context closes, its large pixel buffer, DOM and event queue
  are released. Tiny retired callback owners remain alive until
  `CefShutdown` finishes, preventing late Chromium tasks from touching
  memory that the host has already freed.
- Browser-process and provider DLLs stay mapped until process exit:
  Chromium's CEF runtime cannot safely be reinitialized in this process.
  A new CEF context can be created while another remains open; after
  the last context closes, creation is explicitly rejected. The Qt
  editor should retain one process-wide context if it needs to reopen
  the browser after closing all UI windows.
- `root_cache_path` is configured as a provider-specific
  `cef_runtime/cef_user_data` directory, avoiding the default shared
  CEF profile. Opt-in debug lifecycle tracing uses
  `NORTHSTARCPP_CEF_TRACE_LIFECYCLE=1`.
- Windows OSR input sends proper size-tagged `cef_key_event_t` objects.
  IME preedit and cancellation call CEF's native composition APIs.
  In the staged CEF 150 GNU build, direct `ime_commit_text` did not
  change the DOM; committed UTF-16 code units are sent through
  `KEYEVENT_CHAR` as a tested compatibility path. Unicode values
  round-trip into the engine.ui model.

## Still excluded from production acceptance

- **Sandbox:** the preview uses `settings.no_sandbox=1` and explicitly
  requires `NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW=1`. The staged
  CEF SDK provides `cef_sandbox_win.h` but no verified compatible
  sandbox helper/static library; `libcef.dll` does not export
  `cef_sandbox_info_create`. Remote/untrusted web pages must not be
  loaded in this build. With `NORTHSTARCPP_CEF_REQUIRE_SANDBOX=ON`
  CMake fails deliberately; this negative test passes.
- **Full IME:** tested Unicode commits and a CEF preedit/cancel bridge
  are not sufficient to certify candidate-window positioning, true
  composition visualization, surrogate pairs, selection ranges or the
  Qt input adapter under real OS IME sessions.
- **Zero-copy GPU:** CEF 150 exposes shared-texture handles through
  `on_accelerated_paint`, but these handles are valid only INSIDE that
  callback. The engine must import/copy into an owned GPU resource,
  implement explicit D3D12/Vulkan interop and correct GPU fences before
  exposing it as a stable engine.ui texture. No such production path
  is implemented yet. `NORTHSTARCPP_CEF_REQUIRE_GPU_ZERO_COPY=ON`
  fails CMake deliberately to prevent false release claims.
- **Stability:** prior runs reproduced intermittent access violations
  during multi-browser shutdown. 50/50 processes passed after
  lifecycle changes, but long-duration soak, leak tracking and crash
  dump root-cause confirmation remain release gates.
- **Visual acceptance:** the isolated Chromium Win32 test, Qt editor
  syntax compilation and NUI v3 test have passed. Full Editor/Player
  end-to-end GPU checks on D3D12 and Vulkan, compositor parity,
  frame-time measurements and distribution QA have not been executed.

No production `dist` replacement or Git commit/push was performed.


## HTML5/CSS3 authoring via engine.ui ABI 5 (development preview)

The CEF provider now implements the optional `NORTHSTARCPP_UI_HTML_ABI` (5)
alongside existing shared API 1 / Raster 2 / Input 3. The extension exports
`set_markup(context,host_panel,html)` and `set_stylesheet(context,css)`.
These are backend-specific capabilities discovered through the ordinary
`northstar_module_query` mechanism; no direct Chromium interfaces enter
game code, and native UI remains an available provider.

The canonical `engine.ui` typed `set_property` dispatch recognizes
`html` and `stylesheet` strings for CEF, and delegates to the same
extension implementation. This makes declarative `UIRoot` and `.nui`
property paths work without a parallel browser scripting API.
`class` and `css` element properties also let a developer apply
CSS classes and bounded inline styles. CSS-only reload updates one
provider-owned `<style>` node without rebuilding the DOM or discarding
input focus. New markup is an HTML5 fragment under a logical UI panel;
clicks on the fragment's descendants target that panel's normal
`engine.ui` event handler.

Game code uses the single VFS-backed API:

```js
const page = UI.loadHtmlAsset("ui/cef_provider_demo.html", {
    layer: "cefMenu",
    css: "ui/cef_provider_demo.css"
});
page.onClick("htmlPanel", () => {
    // This is an ordinary engine.ui event callback, not Chromium internals.
});
page.mount();
page.set("htmlPanel", {stylesheet: ":root { color: #efb946; }"});
```

`engine.ui.documents.readTextAsset` accepts only relative `ui/*.html`,
`ui/*.htm` and `ui/*.css` paths with validated components; sources
are read from the existing project/shared VFS rather than file://.
Markup is bounded to 64 KiB for script-authored pages, CSS to 128 KiB;
the provider also verifies bounds and valid UTF-8. HTML source files
are packaged by the ordinary NSP inventory mechanism.

In the Qt NUI Asset Designer, with the CEF provider selected, click
**CEF HTML / CSS...**. It opens trusted `.html` assets from the same
`ui/` directory as the current `.nui`, the matching `.css` companion,
source editors and a live Chromium OSR preview. HTML changes replace
the fragment; CSS edits patch the stylesheet only, with 180 ms debounce.
Saves use atomic `QSaveFile` and honor shared read-only assets. This
does **not** replace the Qt Editor's own toolbars/docks.

Run the visual test UI in the existing Win32 demo, or capture it:

```powershell
powershell -ExecutionPolicy Bypass -File engine/northstarcpp/modules/ui/cef/run_demo.ps1 -Html
powershell -ExecutionPolicy Bypass -File engine/northstarcpp/modules/ui/cef/run_demo.ps1 -Html -Headless -OpenCapture
```

The headless capture is `out/cef-gcc/cef_runtime/northstar_cef_html_demo.bmp`
(and the last visual-QA conversion is `northstar_cef_html_demo.png`).
`northstarcpp_cef_html_css` checks real CSS pixel colors, live CSS replacement,
the typed NUI property route to CEF HTML ABI 5, input event IPC and invalid
HTML rejection. `northstarcpp_cef_html_demo` confirms the styled page paints.
The full isolated suite is **5/5 passing** at the time of this report.

The document has a restrictive browser CSP (no network fetch,
frames, object embeds, or remote styles/scripts). Nevertheless CEF remains
**unsandboxed** in the developer preview; only trusted local project-authored
assets may be used. Production sandbox, GPU zero-copy, full Editor/Player
D3D12/Vulkan acceptance, and conversion of the editor's Qt chrome to HTML
are **not complete**. Do not claim release parity.

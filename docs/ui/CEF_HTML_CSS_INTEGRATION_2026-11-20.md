# CEF HTML/CSS integration — 2026-11-20

Optional engine.ui HTML ABI 5 added. CEF remains a provider; ABI 1/2/3 unchanged.

UI.loadHtmlAsset reads trusted ui/*.html and ui/*.css from VFS and creates a standard UIRoot submitted through engine.ui.documents.apply. Typed html/stylesheet properties share the provider HTML ABI implementation. Qt NUI Designer has CEF HTML/CSS source and live preview. HTML/CSS sample is included in NSP inventory.

QA: 5/5 isolated CEF CTest PASS; JS HTML asset / UI root / SDK modularity tests PASS; modified editor and runtime script binding units GCC syntax PASS. The bootstrap is verified from 49 SDK modules. HTML/CSS pixels and IPC were tested and the HTML screenshot visually inspected.

Demo: powershell -ExecutionPolicy Bypass -File engine/northstarcpp/modules/ui/cef/run_demo.ps1 -Html
Capture: add -Headless -OpenCapture. Image in out/cef-gcc/cef_runtime/northstar_cef_html_demo.png.

Not production: CEF sandbox, GPU zero-copy D3D12/Vulkan interop, full Windows IME, full Player GPU acceptance and replacement of all Qt Editor docks remain outstanding. No commit/push; production dist unchanged.

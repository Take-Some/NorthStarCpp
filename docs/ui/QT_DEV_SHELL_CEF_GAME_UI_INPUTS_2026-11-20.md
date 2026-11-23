# Qt development shell / CEF game UI — 2026-11-20

## Architecture decision

- **Qt Editor** is the development-only shell: Outliner, Details, Content Browser, Gizmo, Material Graph, Profiler and other Qt docks remain intact.
- **CEF** is the intended HTML5/CSS3 presentation provider for **gameplay** HUD, menus, inventory, dialogs and settings in standalone GPU Player and Play-in-Editor.
- **C++** retains rendering, ECS, Jolt/physics, jobs, assets and engine lifecycle. **V8** owns gameplay/UI orchestration through the existing public `engine.ui` document/event interfaces.
- This is **one UI API with multiple providers**, not a second Chromium game engine. Qt is not being rewritten as HTML.
- The CEF developer build is optional, with explicit provider selection and an unsandboxed-preview opt-in. Do not enable or distribute this configuration as production by default.

## Form controls and events

CEF uses standard Chromium form elements inside trusted VFS `ui/*.html` fragments:
- `input`: text, search, password, email, url, tel, number, date, time, datetime-local, month, week, color, range, checkbox, radio, file, hidden, button, submit and reset, subject to native Chromium/OSR behavior.
- `textarea`, `select` (single combobox), `select multiple`, `option`, `label`, and keyboard navigation.
- CEF's offscreen popup paint now composites `PET_POPUP` over `PET_VIEW`. This is necessary for native dropdown option windows, but its CPU RGBA path is still a developer implementation, not GPU zero-copy.
- Existing low-level `NORTHSTAR_UI_INPUT` controls accept a bounded allowlist of HTML input types and common attributes. Full select/textarea markup is authored through HTML5 assets rather than introducing new native node kinds.

Control input/change events from HTML fragments go to their ordinary `htmlPanel` `engine.ui` handler. The event `value` is a JSON string with:
`{ "control": "quality", "name": "quality", "type": "select-one", "value": "high", "checked": null }`.
For `checkbox` or `radio`, `checked` is boolean. For `select multiple`, `value` is an array of selected option values. Text and slider values are strings. Controls created directly through the legacy native input node retain their existing plain-string value convention. No DOM/browser object crosses the public API. The dedicated CEF subprocess emits the provider event; the Player frame drains events on its game thread and publishes `ui.event` to V8.

Example project script:

```js
const settings = UI.loadHtmlAsset("ui/settings.html", {
  layer: "settings", css: "ui/settings.css", captureInput: true
});
settings.onChange("htmlPanel", event => {
  const control = JSON.parse(event.value);
  // Project gameplay script validates control/value and updates the game API.
  if (control.control === "quality")
    Events.emit("settings.qualityChanged", control.value);
});
settings.mount();
// On scene teardown: settings.dispose();
```

- `captureInput:true` makes an interactive full-screen HTML menu capture pointer hit-testing and keyboard/wheel events even without a native Button/Input node. Use `captureInput:false` for passive overlay HUD; interactive HUD regions should explicitly opt into capture until DOM-level hit testing is available.
- HTML/CSS hot reload and auto viewport sizing preserve the same JS `UIRoot` and its event registrations. CSS-only updates do not rebuild the Chromium markup.
- `file` may render a Chromium control, but **file-picker behavior and secure file-to-VFS import are not validated or exposed via `engine.ui`**. The bridge deliberately does not forward file paths/content.
- Browser network access, remote content and arbitrary web browsing are unsupported in this unsandboxed configuration. Full Windows IME, assistive technology, long-duration stability and GPU Player QA remain release gates.

## Verification

- Compile CEF with `cmake --build out/cef-gcc --parallel 4`.
- Run `ctest --test-dir out/cef-gcc --output-on-failure -R northstarcpp_cef` with existing local opt-in smoke configuration.
- `tests/ui_html_asset_smoke.cjs`: trusted VFS, capture policy, reload, resize, ownership.
- `tests/ui_capture_routing_smoke.cpp`: provider-neutral modal vs passive UI routing.
- `cef_html_smoke.cpp`: real Chromium OSR CSS/image, checkbox, radio, range and select IPC round trips.
- `resources/sharedAssets/ui/cef_controls_smoke.html`: HTML control coverage fixture.

**Not claimed:** full standalone Player GPU scene acceptance on D3D12/Vulkan, a production sandbox, GPU zero-copy, complete IME certification, and replacing Qt editor chrome. Production `dist` remains unchanged; no commit or push is part of this task.

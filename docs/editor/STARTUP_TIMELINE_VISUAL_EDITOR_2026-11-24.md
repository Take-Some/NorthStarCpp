# NorthStar — Startup Timeline Visual Editor

## Integration and launch

In NorthStar Qt Editor, open a project scene, then select **Tools → Startup Timeline Editor...**.

The editor starts a native Qt dialog. It edits the project's
`assets/ui/startup/logos.json`, which is the **same configuration
consumed by NorthStar Player**. If the project has no override, it loads
defaults from `engine/northstarcpp/resources/sharedAssets/ui/startup/logos.json`
into an in-memory document; Save creates the project override without
overwriting the engine-wide default.

No manual JSON editing or changes to Player C++ are needed.

## Authoring controls

- `Startup Timeline`: time ruler in milliseconds/seconds, separate
  horizontal lanes for each logo, color-marked visual clips, keyframe diamonds,
  650-ms crossfade region, playhead scrubbing by click or drag.
- Double-click a logo lane to insert a keyframe at the mouse time.
- `Visual Tracks`: add/delete/reorder logo cards, set their YTD
  references, title, duration, start time, transition type and blend,
  and select `fade` or `audio_ripple`.
- `Visual Keyframes`: edit exact local time, opacity, scale,
  X/Y offsets and interpolation by editing the table cells.
- `NAC Sound Events`: edit either timeline-global cues or cues relative
  to the selected logo. Track asset, hashed track ID, cue time,
  duration and gain can be edited. Play auditions original NAC samples
  through the existing engine.audio provider; Stop cancels voice playback.
- `AUDIO / RMS`: read the 20-ms waveform of the user's original
  `boot/logo.mp3` from `boot/logo.envelope.json`, plotted on a
  dedicated timeline lane with NAC event markers.

## Preview

Choose Vulkan or D3D12 and press **Activate GPU Preview**. The host
instantiates the existing `Viewport` on a native QWidget's HWND:
the actual Player VFS/shaders and native Render Provider are used.
The preview updates on timeline scrubbing and playback, including the
three wave/ripple passes. There is no invented QPainter approximation
of the final GPU logo shader.

Audio starts at 0 ms when Play is pressed. Seeking in the Qt UI is
visual only: arbitrary device sample seeking is not exposed by the
current engine.audio API and is **not** claimed. Manual scrubbing
pauses the audio audition to avoid desynchronization.

The native Vulkan swapchain is not captured by `QWidget::grab()`:
use `QtStartupTimelineEditor::captureGpuPreview()` to obtain a real
`Viewport::read_scene_frame_capture` from the GPU backend.

## Persistence and validation

`Open`, `Save`, `Save As`, `Reload` use Qt JSON codecs.
The exact Player `startup_logos::parse_json` validates edited data
before saving. Saving uses QSaveFile's transactional commit and checks
the original file hash to prevent overwriting external changes.
Invalid or conflicting timeline values are rejected.

The JSON array `logos[]` determines clip count (up to 64). Existing
crossfades and soundtrack metadata remain compatible. Reordering
automatically recomputes relative starts, removing stale explicit
starts to prevent accidental overlaps.

## QA

Test target:
`northstarcpp_startup_timeline_qt_smoke`
(CTest name `northstarcpp_startup_timeline_qt`).

Checks include:
- QT offscreen GUI instantiation with the actual engine `logos.json`;
- four logo rows, changed title, added visual keyframe and clip NAC event;
- project override JSON saved atomically, parsed through Player and reopened;
- Windows Vulkan GUI preview using a native child HWND, scrubbing
  through 560/1940/7950/11000 ms; direct GPU framebuffer readback,
  confirmation of original `boot.ytd@bootbg` / `boot.ytd@bootimg`
  and compiled `ui/startup/intro.spv`;
- audio audition timer and NAC voice, clean Stop.

Additional startup tests:
`northstarcpp_startup_logos_manifest`,
`northstarcpp_startup_logos_d3d12`,
`northstarcpp_startup_logos_vulkan`,
`northstarcpp_startup_audio_timeline`.

Local QA screenshots:
`startup_timeline_editor_vulkan.png` (Qt widgets; native child content
may not be included in a Qt surface grab),
`startup_timeline_native_vulkan.png` (real GPU framebuffer).

## Code

- `modules/editor/qt_startup_timeline_editor.hpp`
- `modules/editor/qt_startup_timeline_editor.cpp`
- `modules/editor/qt_startup_timeline_editor_actions.cpp`
- `modules/editor/qt_editor_window_setup.cpp` (Tools menu)
- `tests/qt_startup_timeline_editor_smoke.cpp`
- `engine/northstarcpp/CMakeLists.txt`

## Final validation — 24 November 2026

- Built `out/build/northstarcpp_editor_qt.exe` successfully.
- 6/6 CTest PASS: Qt editor, native Qt Vulkan, manifest, Player D3D12,
  Player Vulkan and original NAC audio timeline (11.47 seconds total wall-clock).
- The Qt Vulkan-native preview explicitly loaded the original
  `boot/boot.ytd@bootbg` and `boot/boot.ytd@bootimg` and the
  compiled `ui/startup/intro.spv` shader.
- Direct GPU capture succeeded: 1356 × 180 framebuffer; visible,
  non-black starfield and NorthStar logo, not an OS/CPU mock.
- Qt GUI test verified new logo, custom title, keyframe, local NAC cue,
  atomic project JSON Save, reload, and short real `engine.audio` playback.
- `git diff --check` passed; no commit or push.
- Local visual QA files:
  `out/build/qa/startup-timeline/startup_timeline_editor_vulkan.png`
  (Qt widgets) and
  `out/build/qa/startup-timeline/startup_timeline_native_vulkan.png`
  (provider framebuffer). The OS-level Qt grab does not include the
  GPU's child HWND pixels; use the latter to inspect rendered imagery.

## Remaining production enhancements

The current editor is an initial integrated multi-lane UI, **not yet**
a full nonlinear media editor. Next improvements: direct drag/drop of
YTD and NAC assets from Content Browser; keyframe dragging with snapping,
Undo/Redo through shared Command API; real audio sample-accurate seek and
waveform editing; full 16:9 detachable preview; per-clip shader parameters
and audio-event visualization of multiple tracks. Vulkan live preview
has been validated on a Qt native window but a final production GPU
profiling pass should be performed in a real project.

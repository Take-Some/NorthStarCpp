# NorthStar Startup Timeline Authoring V2

Date: 2026-11-24. Target: NorthStarCpp 0.8.0-alpha.

## Entry point

Tools -> Startup Timeline Editor... in `out/build/northstarcpp_editor_qt.exe`.

The editor now opens as a non-modal Qt window: drag and drop from the main
Content Browser continues working. Opening the same project again focuses the
existing timeline window instead of creating a duplicate. Project override is
`<Project>/assets/ui/startup/logos.json`, with sharedAssets as the fallback.
The Player's visual JSON schema and timeline scheduler are unchanged.

## Drag & drop from Content Browser

The existing `application/x-northstar-asset-reference` MIME format is consumed
directly. Targets include the visual tracks table, timeline canvas, sound
events table and embedded preview.

- Drag `boot/boot.ytd@bootimg` onto a logo: update its image field.
- Drag `boot/logo.nac`: append a clip-relative NAC cue using the real audio
  track ID (metadata-only `nac::inspect_file` for physical files, or the
  existing VFS + decoder for an archived dictionary).
- Drag a Content Browser child `boot/logo.nac@track-3942835354`: choose
  exactly that validated track and serialize `asset` and `track_id` separately.
- For multi-track NAC dictionaries, choose the desired track.
- Reject path traversal, arbitrary absolute locations, invalid or nonexistent
  NAC entries, and resources other than supported YTD/NAC files.

Safe relative NAC asset references now support user-created project directories,
not just the legacy boot/audio/ui-startup folders.

## Native keyframe dragging and snap

Existing golden diamonds in the Startup Timeline can be moved with the mouse.
The cursor is converted to the clip's local time. Keys are constrained
between adjacent keys and the clip endpoints. Available snap modes:
Off / 10 / 25 / 50 / 100 / 250 ms.

Intermediate drag updates resample preview without checkpoint spam. On mouse
release exactly one revisioned edit is committed. Mouse-down, mouse-move and
mouse-up are exercised in real Qt GUI tests, including a 50ms snap and Undo.

## Commands API and Undo/Redo

The new typed service `engine.editor.startup-timeline` version 1 is registered
in the shared `EngineApiRegistry`. Interface:
`IEditorStartupTimelineCommandsApi` in
`modules/api/include/northstarcpp/editor_startup_timeline_commands_api.hpp`.

Operations: execute(batch), undo(expected_revision), redo(expected_revision),
document(), revision(), canUndo(), canRedo(). Commands require matching
nonzero revisions. Undo and redo operate on the JSON in memory; up to 128
checkpoints are retained, no-op edits do not create entries.

This is an explicitly typed document-command service: scene actor commands
cannot safely modify a startup manifest. Undo/Redo controls and Qt keyboard
shortcuts are available in the timeline editor. Save still uses atomic QSaveFile
and a disk SHA-256 conflict check.

## Larger cinematic preview

`Cinematic Preview` opens a separate large (initially 1500 x 900), resizable
window with its own actual native GPU viewport and swapchain. It shares the
authoritative logo JSON and playhead with the main Qt Startup Timeline, using
the original Vulkan or Direct3D12 renderer and YTD/shader asset pipeline.
The embedded preview remains independent, and closing the cinematic window
releases only its own render host.

The engine audio backend still lacks arbitrary sample-accurate seek. Scrubbing
shows the correct image, while full NAC audition starts from time zero.

## Acceptance

Main editor and isolated Qt Startup Timeline test compile and link. Existing
D3D12/Vulkan logo tests and NAC tests remain operational.

On November 24, 2026 the full seven-test subset passed (7/7; 28.69 s):
- Qt Startup Timeline authoring, actual native mouse drag and one checkpoint;
- Vulkan embedded + cinematic native HWND, rendering YTD and SPIR-V;
- D3D12 embedded + cinematic native HWND;
- Manifest parsing;
- D3D12 GPU startup logos;
- Vulkan GPU startup logos;
- Audio timeline.

Tests also verify Content Browser MIME, actual NAC track IDs, rejection of
unsafe paths and unknown tracks, stale command revision denial, Ctrl undo
semantics, non-modal editor lifetime, atomic Save and Player parser reload.

## Code paths

- `modules/editor/qt_startup_timeline_editor.hpp`
- `modules/editor/qt_startup_timeline_editor.cpp`
- `modules/editor/qt_startup_timeline_editor_actions.cpp`
- `modules/editor/qt_startup_timeline_editor_extensions.cpp`
- `modules/api/include/northstarcpp/editor_startup_timeline_commands_api.hpp`
- `modules/editor/window_startup_logos.hpp`
- `modules/editor/qt_editor_window_setup.cpp`
- `tests/qt_startup_timeline_editor_smoke.cpp`
- `engine/northstarcpp/CMakeLists.txt`

Remaining enhancements include snap-to-audio transients, bezier curves,
Undo/Redo integration with the host-wide asset revision journal,
sample-accurate engine.audio seek, and aspect-locked cinematic export.

All changes are local. No commit or push.

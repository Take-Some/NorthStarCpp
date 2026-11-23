# NorthStarCpp — persistent "PLAYING FROM EDITOR" indicator

Date: 2026-11-19
Scope: Qt Editor / Play In Editor for **all projects**

## Symptom

The native top-left **PLAYING FROM EDITOR** badge appeared during
startup, then could disappear behind the embedded Player's GPU HWND.

## Root cause and fix

The badge is a `QLabel` with its own Win32 child HWND. The Player runs
in a separate process and owns a sibling, full-surface render HWND.
Previously `QtPlaySurface::synchronizePlayerWindow()`:

1. Tied the badge's visible state to whether Player HWND discovery
   succeeded *on that poll*.
2. Adjusted Qt / Win32 badge z-order before resizing the Player HWND.
3. Did not unconditionally restore the badge's native z-order following
   a GPU swapchain reset, window restack or transient HWND replacement.

The badge now follows the **Play-session process ID** instead of the
transient child HWND. Missing or recreated render windows do not hide it.
A new `keepPlayingBadgeAbovePlayer()` runs after child window geometry
synchronization, independently of game contents. It ensures the existing
QLabel native child is visible and moves **that child only** to
`HWND_TOP` relative to the Player. It does **not** set global topmost,
steal input focus, or add UI assets to any game project. It continues
to be mouse-transparent. Eject hides the parent overlay; possession
shows it; ending Play clears the process ID and hides/removes the badge.

## Regression test

The existing `northstarcpp_play_in_editor_render_qt` test now verifies:

- badge text and native HWND visibility after Player attachment;
- its z-order before Play/Eject/Possess transitions;
- simulated GPU window restack (placing Player above the badge);
- automatic recovery without clicks or input to the editor;
- persistence at least 2.6 seconds after attachment;
- Escape exit and restoration of the editor workspace.

The existing `northstarcpp_play_in_editor_qt` native IPC/overlay
lifecycle smoke continues to cover initial badge visibility and cleanup.

**Verified:** `cmake --build out/build --target northstarcpp_editor_qt`
passed; `ctest --test-dir out/build -R
'^northstarcpp_play_in_editor_(render_qt|qt)$' --output-on-failure`
passed 2/2 (~19.22 seconds).

## Limitations

The tests validate Qt visibility and Win32 child-window ordering on the
native Player path. They are not screenshot-based color readback tests
of each frame, nor a manual multi-hour play session in every project.
The shared editor overlay is project-independent, so the change applies
equally to project scenes loaded from different roots.

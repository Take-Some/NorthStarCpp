# Persistent PLAYING FROM EDITOR — GPU compositor (2026-11-19)

Scope: all Qt Editor Play In Editor sessions. No project changes.

## Root cause

Previously the badge existed only as a native Qt QLabel child HWND
above a separate-process Player GPU HWND. Native window restacking or
swapchain changes could hide it despite Qt raise()/HWND_TOP retries.
Earlier tests checked native-window state, not pixels.

## Implementation

- `Viewport::set_play_in_editor_indicator` is enabled only for a Player
  launched with `--embed-parent`; disabled for standalone games.
- `viewport_pie_badge.hpp` defines a dark upper-left panel, yellow
  accent, and white `PLAYING FROM EDITOR` glyphs.
- In `Viewport::State::prepare_ui_overlay`, the engine appends these
  host-owned nodes after each game-authored UI document, even when
  project scripts replace or clear the HUD. They are drawn in the same
  engine.render final UI pass / GPU swapchain as the game image.
- `QtPlaySurface::setGpuBadgeComposited` keeps the native Qt badge
  only while the GPU Player window is loading. Once attached, the
  temporary QLabel is hidden; there is no double label or HWND
  z-order dependency. Native handshake smoke still uses this fallback.
- Player logs `[engine.pie] gpu_badge=ENABLED provider=...` on start.

## Tests

`northstarcpp_pie_badge`: 600 changes of project HUD / cleared HUD.
`northstarcpp_pie_badge_gpu`: true post-compositor D3D12 WARP RGBA
capture with game HUD A, HUD B, and cleared HUD. Initial badge region
changed 1,277 pixels; text has 505 bright glyph pixels; yellow
accent present; after clearing HUD badge residual = 0 pixels.
`northstarcpp_play_in_editor_render_qt`: GPU-authoritative badge
delegation, Player/Editor IPC, Play/Eject/Possess/Escape.
`northstarcpp_play_in_editor_qt`: native startup fallback and exit.
All four test targets passed at last regression.

Vulkan image parity not claimed: local device lacked Vulkan 1.3
graphics/present with dynamic rendering and synchronization2.

## Deployment

Rebuild and restart BOTH
`out/build/northstarcpp_editor_qt.exe` and
`out/build/northstarcpp_player.exe`. Check
`NORTHSTARCPP_PLAYER_EXECUTABLE` and Editor Game > Set Player
Executable if pointing to a stale Player. No commit/push made.

This GPU approach supersedes
`docs/EDITOR_PIE_PLAYING_BADGE_PERSISTENCE_2026-11-19.md`
(which relied on native window z-order).

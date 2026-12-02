# NorthStar Engine — declarative startup logos

## Configuration file and priority

1. Project override: `PROJECT/assets/ui/startup/logos.json`.
2. Engine fallback: `engine/northstarcpp/resources/sharedAssets/ui/startup/logos.json`.
3. If neither is present, the built-in **one-card** NorthStar fallback is used.

Only Player runs the timeline automatically on regular game launch.
`--no-startup-logos` and environment `NORTHSTARCPP_DISABLE_STARTUP_LOGOS` disable it for automated launch and performance comparisons.

## JSON schema v1

`logos` is the ordered **JSON array** describing how many logo/cards exist. **Do not set `count` or `logo_count`** — both are rejected to prevent conflicting definitions. As many as 64 entries may be authored, up to 180 seconds of total timeline (configurable bounds in C++ for safety). The runtime reads the array on launch; entries may be added or removed without recompilation.

Each element supports:

| Key | Type | Meaning |
| --- | --- | --- |
| `name` | string | Label or text-card title; can be empty if `path` is present |
| `path` | string, optional | VFS texture ref `directory/name.ytd@entry` (native NEF8/YTD), not an absolute Windows path |
| `subtitle` | string, optional | Additional label for text cards |
| `credit` | string, optional | Attribution / technology description |
| `effect` | `fade` or `audio_ripple` | GPU fade or three-ripple soundtrack-reactive blur; ripple requires a real image |
| `hide_text` | boolean | Avoid drawing overlapping text when the name is baked into a PNG/YTD logo |
| `start_ms` | unsigned integer | Absolute start time. Omit to place directly after the previous logo |
| `duration_ms` | unsigned integer | Clip duration, minimum 250 ms and maximum 20,000 ms |
| `fade_ms` | unsigned integer | Blend/fade duration, at most half the clip |

Top-level options:

| Key | Type | Meaning |
| --- | --- | --- |
| `version` | 1 | Manifest version |
| `enabled`, `skippable` | boolean | Playback policy |
| `background_image` | VFS reference | Persistent pre-game background image |
| `shader_hlsl` | path under `ui/` | D3D12 UI shader |
| `shader_spirv` | path under `ui/` | Vulkan compiled UI shader |
| `audio_envelope` | `.envelope.json` VFS path | RMS + measured onset metadata derived from the real soundtrack |
| `logos` | JSON array | Defines both content and number of startup cards |
| `audio_cues` | JSON array | Independent timed NAC voice events; fields: `asset`, `track_id`, `at_ms`, `duration_ms`, `fade_in_ms`, `fade_out_ms`, `gain` |

Example additional graphic logo:

```json
{
  "name": "Your Studio",
  "path": "boot/studio.ytd@company_logo",
  "effect": "fade",
  "duration_ms": 2000,
  "fade_ms": 350
}
```

All path references are project/sharedAssets VFS paths. **Absolute paths, path traversal and non-YTD image paths are rejected** in v1. The old `cards` field is still read for existing projects, but do not combine it with `logos`.

The official NorthStar `boot/boot.ytd@bootimg` is the first `audio_ripple` entry and uses the original `boot/logo.mp3` converted to the one-track `boot/logo.nac`. Two more existing entries provide text-only technology acknowledgments for Vulkan/Direct3D12 and Jolt/FLECS/V8. Additional vendor logos must be provided as real, suitably licensed images rather than invented assets.

## Verification

Manifest test exercises one, twelve and the real three-item `logos` arrays, VFS references, unsafe-path rejection, old `cards` compatibility, timeline and skip.

```powershell
ctest --test-dir out/build -R northstarcpp_startup_logos_manifest --output-on-failure
```

GPU output remains on the main Viewport's `engine.ui` compositor for both D3D12 and Vulkan. Only a clip with `effect: audio_ripple` invokes the soundtrack-responsive GPU blur; subsequent fade cards have separate regular UI rendering. The Player does not create a separate DX/Vulkan device for the splash.

Project precedence is file-system based. A distributable game must include its manifest and referenced YTD/NAC assets with suitable redistribution rights.

## End-to-end Player acceptance (2026-11-23)

Built `northstarcpp_player.exe` with the new dynamic JSON loader and started
the real `WindFoliageLab/main.nscn` scene in Vulkan mode without the
`--no-startup-logos` override. The launch was verified in the application
startup report:

- `startup.logos.audio`: 20-ms loudness analysis loaded
- `startup.logos`: `enabled=true provider=vulkan` at +669.656 ms
- `startup.logos`: `finished` at +13,005.847 ms
- `frame.first`: began at +13,005.882 ms — AFTER the complete logo timeline
- `outcome`: READY, 0 warnings, 0 failures

Only this QA Player instance was gracefully closed after verification.

CTest: four of four startup tests passed: manifest dynamic sizing, D3D12
GPU, Vulkan GPU, and original NAC audio playback. These timings are
bootstrap timestamps, not GPU frame latencies.

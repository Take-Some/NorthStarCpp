# NorthStar First Playable Runtime — integration gate

Date: 2026-11-20
Workspace: `C:\Users\Kayla\Documents\NorthStar\NorthStarCpp`
Scope: current local working tree and an **existing** `out/build` Player, NOT a clean rebuild or a released game.

## Intent

A true First Playable is one uninterrupted playable game session using **one authored scene**:
load -> Pawn possession -> Jolt movement/contact -> skeletal animation -> ADS/fire ->
vehicle enter/exit -> at least two NPCs -> weather change -> save -> process exit ->
cold restart -> verify restored state. Repeat the **same scene and camera path** with
D3D12 and Vulkan and collect CPU/GPU frame time, memory, captures and crash evidence.

**No collection of isolated CTest passes is sufficient to close this criterion.**
The new gate explicitly records every one-session requirement as `pending`
until an actual game scenario and externally verified evidence exist.

## Added / updated

- `tools/first_playable_gate.py`: non-destructive QA orchestrator; registers
  available project scenes, runs targeted CTest groups, launches real
  Player/Jolt/V8 project initialization, optionally runs the 520-frame
  KaylaNightCity gameplay probe, preserves per-case logs and immutable JSON
  summaries under `out/qa/first_playable/<UTC>/`.
- `Projects/VehicleSystemsTest/assets/vehicles/scout_01.nvehicle`: independently
  authored player-scout physics profile. Fixed the missing rig path referenced
  by `assets/scripts/main.js`, which previously produced
  `VehicleLab.start: Error: engine.vehicle configure rig failed`.
  The wheel visual references are distinct and need live viewport validation.
  The root `.gitignore` currently excludes `Projects/VehicleSystemsTest`, so
  this newly created rig is **local only / untracked** unless separately
  and explicitly included in a future authorized commit.
- `tests/nightcity_gameplay_live_acceptance.py`: accepts the current exact MT28
  success log in addition to the historical text. All other checks, including
  actual NPC displacement, clip switching and zero script/AI errors, remain.

No original Rockstar source, shaders or resources were copied; no NorthStar
production `dist`, Git branch or existing gameplay script was replaced.

## Commands

```powershell
# Static inventory; returns 2 because this is not a runtime acceptance:
python tools/first_playable_gate.py --profile quick

# Existing built binaries; returns 3 while acceptance remains incomplete,
# 1 if any measured test fails:
python tools/first_playable_gate.py --run --profile quick

# Adds crowd, ADS, SDK compatibility, GPU/provider checks and long Night City:
python tools/first_playable_gate.py --run --profile full --timeout 90

# Re-run actual 520-frame Night City simulation on current Player:
python tests/nightcity_gameplay_live_acceptance.py out/build/northstarcpp_player.exe
```

Exit codes: `0` reserved for future **fully accepted** First Playable;
`1` measured failure; `2` plan-only; `3` executed but acceptance incomplete.

## 2026-11-20 observed results

**Quick** — final executed report:
`out/qa/first_playable/20261120T135529153865Z/summary.json`
- Six native tests PASS: Jolt, Player Blueprint Physics, Animation Graph,
  Navigation NavMesh, Vehicle Cabin, SaveGame.
- Player `--runtime-init-smoke` PASS for KaylaNightCity, VehicleSystemsTest,
  AbbyPistolDemo on D3D12/Jolt. VehicleSystemsTest was retested after adding
  `scout_01.nvehicle`.
- `NorthStarFirstPersonPlatform` scene was present during initial discovery
  but **disappeared from the working tree concurrently**. Git reported its
  existing paths as deleted. This session did not delete or restore them.

**Full** — executed report:
`out/qa/first_playable/20261120T135553634871Z/summary.json`
- Jolt, Player Physics, Animation Graph, NavMesh, Navigation Crowd, Vehicle Cabin,
  SaveGame, D3D12 sky GPU uniforms and Vulkan sky GPU uniforms PASS.
- Real Player bootstrap on **both D3D12 and Vulkan** PASS for KaylaNightCity,
  VehicleSystemsTest and AbbyPistolDemo (three scenes × two providers).
  Bootstrap is NOT screenshot parity or live gameplay validation.
- `northstarcpp_pistol_ads_gpu_continuous`: FAIL because project VFS root
  no longer exists (missing First Person Protocol project).
- `northstarcpp_player_sdk_boot_compatibility`: FAIL for same missing project.
- `northstarcpp_renderer_parity_fixture_hardware`: FAIL on hardware Vulkan
  object-ID picking, `hit=-1`, for centered cube. **Real renderer blocker**.
- `nightcity:live_npc_and_vehicle`: initially failed due stale log matching,
  not gameplay failure. Standalone corrected rerun subsequently **PASS**
  at 520 frames: both NPCs physically displaced, walk/idle clips appeared,
  MT28 initialized, and no reported AI/animation errors.

These tests used the *existing* Player executable. Full source clean-build,
shader parity, driver/device-loss recovery, actual First Playable screenshot
captures, exported game package and manual gameplay acceptance remain unverified.

## Next engineering actions, ranked

1. Restore or intentionally replace the deleted FPS project via the owner of
   the concurrent workspace change; then rerun ADS and SDK compatibility.
2. Fix Vulkan object-ID attachment/picking in the real provider. Preserve
   strict parity fixture assertions; capture diagnostic images and GPU markers.
3. Capture a single real gameplay session in a designated scene, with all ten
   required interactions and save/restart; no synthetic PASS from boot smoke.
4. Validate new Scout 01 visual wheel bindings and driver enter/exit in a
   real windowed Player session.
5. Finish World Origin / TaskGraph / GPU Residency integration, run current
   source rebuild plus clean release acceptance, then profile p95/p99.

## Safety of evidence

Reports contain command, exit code, timeout, tail output, source revision and
dirty state, Player SHA-256, and machine identity. Existing build artifacts
might predate uncommitted source changes; a successful test is never presented
as proof of a freshly compiled engine or full production readiness.

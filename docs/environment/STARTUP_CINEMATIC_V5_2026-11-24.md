# Startup Cinematic V5 — Single Shot — 2026-11-24

## Implementation

The official shared-assets startup manifest now has one NORTHSTAR image clip, zero technology credits or crossfades, 12,300 ms duration, and one original NAC cue (12,069 ms). The original MP3 and NAC are unchanged. The generic sequencer and Qt multi-clip authoring remain available for project overrides.

The clip duration is passed through the existing cinematic UI constants. Ripple age is calculated in actual seconds, preserving the measured 560, 1060 and 1940 ms acoustic accents rather than stretching them with the longer clip. Low, mid and high bands control scattering, reveal, sharpness and glow. The volume and camera continue on the global timeline through the final blackout.

## Verification

- Vulkan SPIR-V compiled, native NSP category archives republished.
- Player and Qt Editor built and linked successfully.
- 7/7 targeted startup manifest, audio timeline, D3D12/Vulkan GPU and Qt preview tests passed (29.09 s).
- GPU capture at former credit boundaries 4299, 4300, 7650, 8400 and 10850 ms retains the original wordmark. Bright pixel counts agree on both providers: 8168, 8168, 7845, 7893, 7417. Final framebuffer at 12299 ms has zero summed RGB on both.
- Full device-clock sequence QA at 1920x1080, original audio muted for measurement: Vulkan 744 draws, GPU mean 5.216 ms, audio advance during draw mean 16.438 ms / p95 17 ms / max 33 ms; D3D12 609 draws, GPU mean 6.178 ms, audio advance during draw mean 11.511 ms / p95 32 ms / max 57 ms. Both reached the final blackout, exit 0.
- The device-clock measure is not physical speaker-to-display latency. No subjective real-time audiovisual acceptance or external latency measurement was performed.

Logs: out/build/qa/cinematic_v5_build.log, cinematic_v5_test.log, cinematic_v5_player_build.log, cinematic_v5_full_av_build.log, cinematic_v5_av_vulkan.log, cinematic_v5_av_d3d12.log.

No commit or push. The general HDR render graph and temporal history integration remain open.

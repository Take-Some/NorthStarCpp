# Startup Cinematic V6 — Stable Logo Motion

## Implementation
- Single-shot cinematic uses a stationary premultiplied logo atlas. Scale and opacity are evaluated from the authored keyframes at the absolute playhead and transmitted as FP32 GPU parameters (compositor mode 12, existing 12-float ABI). No CPU resizing or nearest-neighbor resampling of moving text every frame. Other project manifests, multi-clip and offset tracks retain their original layout behavior.
- Removed radial UV displacement from optical reveal: audio controls light, not geometry. Replaced binary pulse onset/cutoff with smooth attack/release. Subtle spectral influence on focus and light. Added an onset-triggered diagonal highlight and a slower reverse traveling highlight during hold.
- Reduced zoom range, continuous smoothstep segments, quintic easing for camera trajectory with a subtle arc. Retained the single 12.3s logo and original NAC.
- Applied the same GPU pose to Player, Qt preview, and GPU QA. Vulkan SPIR-V compiled.

## Evidence
- 7/7 targeted tests passed, 29.16s, including equality of the stationary UI document at 3000/8000ms and monotonic scale with bounded increments at every 1ms sample.
- D3D12 and Vulkan GPU captures resolve the same logo through former clip boundaries; final RGB energy zero. Both full device-clock runs reached 12.3s blackout.
- Full 1080p A/V QA (muted audio, concurrent system workload, not physical display-to-speaker latency):
  - Vulkan: 743 draws, CPU draw mean 16.423ms, p95 17.546ms, GPU mean 4.847ms, p95 5.962ms.
  - D3D12: 737 draws, CPU draw mean 1.625ms, p95 2.637ms, GPU mean 5.040ms, p95 6.889ms.
- Player window translation unit compiled. Normal production build attempted twice, blocked by Windows NSP archive sharing violation (running Player PID 2320 at final check). No forced process termination. QA executable built using a separate Ninja graph with publication omitted; official build graph unchanged. Working-tree HLSL/SPIR-V explicitly copied into test project. Qt generic preview tests passed; no subjective playback or physical A/V acceptance.
- Existing production binaries and full NSP publication not updated. Close Player before normal build. Logs: out/build/qa/cinematic_v6_*.log.

No commit/push.

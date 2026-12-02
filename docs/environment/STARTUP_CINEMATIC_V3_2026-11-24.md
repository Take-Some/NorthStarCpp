# Startup Cinematic V3 — 2026-11-24

## Implemented

- Native `engine.audio` optional clock extension ABI 4. ABI 1–3 remain intact. The Windows provider queries `waveOutGetPosition(TIME_SAMPLES)`, maps device output frames to source PCM frames with resampling, handles the 32-bit output counter wrap, and preserves a bounded clock history after naturally retired one-shots. Unsupported device/provider returns no clock rather than a fabricated position.
- Player and Qt playback can sample the intro from the long zero-origin original NAC master voice; the authored silent tail continues after playback completes. Manual scrubbing remains deterministic.
- Source PCM stereo 2048-point Hann FFT, causal 20-ms hops, 604 samples per band (20–250 Hz, 250–2000 Hz, 2000–20000 Hz). Original MP3 and NAC not regenerated. RMS and onset markers preserved.
- HLSL and SPIR-V: procedural world-space participating medium, 16 fixed ray steps, Beer–Lambert transmittance, moving shader camera with genuine geometric parallax, two-point shutter integration, spectral scattering/bloom/streak parameters. The original logo stays foreground.
- The compositor's existing 12-float ABI is unchanged: variant 9 carries three exact UNORM8 bins in the unused cinematic seconds field as a 24-bit integer representable in FP32. Legacy variant 8 remains available.
- The new volume is active in the reactive wordmark clip. Credits continue to use the original authored background. The optics calculate floating-point radiance and compress it to SDR; this is not an HDR10/scRGB swapchain or a general motion-vector/history blur.

## Acceptance

- Compiled the native audio DLL, runtime, viewport, startup GPU/audio tests, Player and Qt Editor.
- 5/5 profile tests passed: manifest, D3D12 GPU, Vulkan GPU, startup NAC timeline, mixer clock mapping.
- 3/3 Qt authoring and actual GPU preview tests passed.
- 2/2 provider compatibility tests passed.
- Separate real-device diagnostic: `northstarcpp_audio_provider_smoke.exe clock`. Silent 24 kHz source, 24,000 frames, 67 valid monotonic observations, finished in 1028 ms, exit 0. The mixer test separately checks source position before start, during resampling, and after natural retirement.
- SPIR-V compiled and the category NSP archives republished via Asset Cooking Pipeline.

Logs: `out/build/qa/cinematic_v3_build.log`, `cinematic_v3_player_build.log`, `cinematic_v3_test.log`, `cinematic_v3_qt_test.log`, `cinematic_v3_audio_provider.log`.

## Remaining validation / engineering

The real-device diagnostic is not a measurement of speaker-to-display A/V skew. Timeline samples are in integer milliseconds and frames present at the render cadence. Measure presentation/driver latency and A/V drift in a full Player recording before claiming sample-accurate audiovisual output. The full shared Render Graph FP16 HDR pipeline, swapchain output, motion-vector temporal blur, editable Camera Actor, and continuous volumetric credits background remain follow-up work. No commit or push.

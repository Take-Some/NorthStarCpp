# Cinematic V7 — musical score and spatial lighting

Single 12.3s NorthStar logo; original audio unchanged. V6 stationary GPU atlas and stable geometry preserved. Later spectral rises measured at 4100, 5720 and 7080 ms; tests validate actual band increases around these cues and audio decay after 8s. HLSL and GLSL implement smooth score pulses, a cooler moving key and warmer rim source in world-space volumetric scattering, nested density filaments, cinematic push/arc/settle camera, silver reverse and gold forward optical highlights, edge lighting and coda attenuation. Qt preview uses the same interpolated RMS as Player where spectral metadata is present. Later cues are authored constants tied to the official soundtrack, not a general beat detector.

7/7 targeted CTest passed (30.29 s). New GPU captures at 4100/4440/5720/6220/7080/7500/8400/10850 ms; final blackout passed. Full 1080p muted device-clock tests: Vulkan 742 draws, GPU mean 5.699ms, p95 6.666ms; D3D12 742 draws, GPU mean 4.272ms, p95 7.489ms. Both exit 0. No subjective visual acceptance or physical speaker/display latency measurement.

Normal Release build succeeded; five category archives republished, Editor relinked; Player uses updated shared shaders/manifest. No commit/push, SemVer change or external release. Logs out/build/qa/cinematic_v7_*.log.

# NorthStar Cinematic Studio Intro — 2026-11-24

Implemented in the existing startup timeline and UI renderer, without changing the provider UI ABI.

## Authored timeline

The original boot/logo.mp3-derived NAC and its measured 20 ms envelope are unchanged. The three measured rises are 560, 1060 and 1940 ms. The third is the major impact. The existing 12.3 s sequence retains its three clips and 650 ms crossfade; the logo starts with scale 1.22 and gradually settles to 0.96. The soundtrack declines around 8.2 s. The final card fades slowly into a black compositor overlay, rather than transparency exposing the underlying game sky.

The shared manifest enables cinematic=true. Legacy manifests without the flag retain their ordinary progress and skip UI. The cinematic presentation hides the HUD but retains skip input.

## GPU optical model

intro.hlsl and intro.frag implement the same radial wave expansion, progressive focus, mild refraction, source-derived blue-white bloom, vignette and color grading. A 5x5 binomial filter avoids visible duplicate glyphs. The original YTD nebula and NorthStar wordmark remain the actual source images. The shader does not use wall-clock noise or random flicker. Vulkan intro.spv was compiled targeting Vulkan 1.2. The master blackout is emitted by Sequence::sample using absolute timeline time.

Responsive credit typography uses native UI font_size_percent and real HarfBuzz advance-based text_align. The default font_scale behavior remains available.

## Validation

Release Player and Qt Editor build succeeded. Startup CTest subset 7/7 PASS, 28.44 s. Real D3D12 and Vulkan captures use a 768x432 client area and the authored sequence poses. Bright pixel counts at 360 / 1020 / 1750 / 2700 ms: 0 / 5 / 7353 / 8212 on both providers. Temporal RGB delta: 21384902. Final master fade energy drops from 11955165 to 1222426 on D3D12 and 11604163 to 871424 on Vulkan (includes underlying framebuffer border). Visually inspected six-frame Vulkan contact sheet: original nebula visible, title-safe credits centered, black final frame.

QA images: out/build/engine/northstarcpp/startup_logo_{vulkan,d3d12}_{blurred,ripple1,ripple2,sharp,credits,blackout}.ppm.
Contact sheet: out/build/qa/startup-timeline/cinematic_vulkan_contact.jpg.

Audio synchronization uses the measured PCM-envelope timestamps and runtime voice scheduling; device sample-clock latency was not independently measured. The optical simulation is screen-space, not a physical volumetric ray-tracing system. Additional native UI smoke build attempted after the successful startup suite; blocked by a concurrent NorthStarAudioClockApi contract compilation error. No unrelated source was reverted. No commit or push.

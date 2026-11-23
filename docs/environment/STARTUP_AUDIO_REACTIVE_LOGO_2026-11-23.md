# NorthStar Engine — audio-synchronized startup logo

## Sources

- Original sound: `engine/northstarcpp/resources/sharedAssets/boot/logo.mp3` (unchanged, 12.069 s, stereo).
- Native sound: `sharedAssets/boot/logo.nac` (48 kHz PCM16, NEF8, one track, ID 3942835354).
- Audio analysis: `sharedAssets/boot/logo.envelope.json` (604 RMS samples at 20-ms intervals).
- Background: `sharedAssets/boot/boot.ytd@bootbg`.
- Logo: `sharedAssets/boot/boot.ytd@bootimg`.
- Timeline: `sharedAssets/ui/startup/logos.json`.
- D3D12 shader: `sharedAssets/ui/startup/intro.hlsl`.
- Vulkan shader: `sharedAssets/ui/startup/intro.frag` compiled into `intro.spv`.

## Original audio-derived transition points

| Ripple | Measured rising onset | State |
| --- | ---: | --- |
| 1 | 560 ms | blurred logo begins to resolve |
| 2 | 1060 ms | second resolving wave and brightness gain |
| 3 | 1940 ms | loudest crescendo, final sharpness and strongest glow |

The waveform is analyzed offline from the EXACT WAV decoded from logo.mp3 and packed to NAC. The 604 quantized 20-ms RMS values are interpolated on the Player timeline and passed to shaders, not synthesized from fake background noise. Visual sharpness persists after every wave; brightness follows ongoing loudness. The logo and background occupy separate UI atlas layers, so the background is never blurred by the logo effect.

## Host, provider and timing

Engine.audio plays the single user-provided NAC track. Startup AudioPlayback validates the VFS envelope and anchors the visual effect to acceptance of the playback voice, compensating for synchronous audio initialization time. Viewport::set_startup_logo_reveal forwards progress, loudness and three measured onset positions through the existing 12-float native GPU UI shader ABI; D3D12/HLSL and Vulkan/SPIR-V use the same timebase.

Regenerate both the NAC audio and loudness metadata:

    python tools/dev/import_startup_logo_audio.py

Verify without rewriting the original MP3:

    python tools/dev/import_startup_logo_audio.py --verify-only

Validate audio and GPU paths:

    ctest --test-dir out/build -R northstarcpp_startup_audio_timeline --output-on-failure
    ctest --test-dir out/build -R northstarcpp_startup_logos_ --output-on-failure

## Limitations

Synchronization is based on the authored audio timebase and on the accepted audio voice start, not the actual output device sample cursor. Hardware sample-accurate synchronization under variable output latency requires adding a device sample-position query to engine.audio. If an external Player holds an NSP open, Windows may prevent the asset-cooking pipeline from replacing that pack; do not forcibly close other sessions.

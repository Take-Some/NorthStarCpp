# NorthStarCpp Weather VFX — 2026-11-19

Reference: user-provided vfx(3).zip, 201 ZIP records, 4,409,547 uncompressed bytes.
Local installed technical reference: C:\Games\Grand Theft Auto V.

## Reference findings
The source archive separates cloud selection/settings (CloudHatSettings, CloudSettingsMap), weather (VfxWeather), GPU particles (PtFxGPUManager), puddles (Puddles), lightning (VfxLightningSettings) and volume fog (FogVolume). Our implementation borrows these high-level subsystem responsibilities, not proprietary code or assets.

## Copyright / reusable assets
No Rockstar scripts, shaders, material textures, particle data, images, sounds, original GTA models, or RPF archive contents have been copied into NorthStarCpp. The installed GTA V files are reference material only. Redistribution of original game assets in a general engine asset pack requires relevant rights or permission.

## Work delivered
- SkyWeatherDirector / SkyEnvironment: existing clear, scattered, overcast, rain, storm, snow, fog profiles, TimeCycle and local Environment Volumes, continuous cloud wind, transition and lightning envelope.
- New sky_weather_probes.hpp: five camera-local sample positions, each with two deferred PhysicsScene roof/ground queries, maximum ten per quarter-second. Uses existing thread-safe physics queue; no synchronous render-thread raycast. Moving camera exposure smoothed across weather boundaries.
- New vfx_weather_contact.hpp: neutral physics-to-VFX contact record.
- vfx_domain_systems.hpp: smooth mixed rain/snow, wind, sparse fog wisps, contact-valid surface splashes, expanding ground ripples, finite particle budgets and culling on camera teleport. Ground contact requires a real physics hit, not a y=0 assumption.
- window_runtime_frame_loop.inc: wire real observer and roof exposure to authored weather; both manual and timecycle VFX receive ground contacts.
- viewport_weapon_fx_sprites.hpp, viewport_frame_scratch.hpp, viewport_draw.cpp: twelve stable alpha Materials V2 sprite categories, new weather VFS texture sources, fallback when absent, ground-plane ripple orientation, camera-independent weather fallback in non-FPS scenes.

## Engine default weather assets
Root: engine/northstarcpp/resources/sharedAssets/textures/vfx/weather

Original, deterministic, self-generated files:
rain_streak.png / rain_streak.rgba8
snow_crystal.png / snow_crystal.rgba8
rain_splash.png / rain_splash.rgba8
puddle_ripple.png / puddle_ripple.rgba8
fog_wisp.png / fog_wisp.rgba8
weather_atlases.xml

Each runtime RGBA8 is 576x96 pixels with six opacity bands (96x96 per band). Their PNG previews use identical pixels. The generator is tools/generate_weather_vfx_assets.py and needs only Python standard library. Run it with --verify to check byte-for-byte reproducibility.
The viewport reads five atlases via AssetStore shared/project VFS, and retains the previous procedural fallbacks if the engine pack lacks them.

## User-facing authoring
Scene sky JSON may include weatherPreset:"storm" and weatherTransitionSeconds:12. Runtime scripts may call Sky.setWeatherPreset("rain",15), Sky.setWeatherPreset("snow",25), Sky.clearWeatherPreset(10).
Fog-only profiles trigger near-field mist. Existing weather audio includes procedurally generated rain/wind and delayed thunder. One Sky/TimeCycle world clock owns simulation time; the audio, VFX and GPU consume it.

## QA and limitations
7/7 Release CTest PASS in out/q7 on 2026-11-19:
northstarcpp_audio_environment_mixer;
northstarcpp_sky_weather_probes;
northstarcpp_sky_weather_profiles;
northstarcpp_sky_gpu_uniform_d3d12_hardware;
northstarcpp_sky_gpu_uniform_vulkan_hardware;
northstarcpp_weapon_fx_sprite_batches;
northstarcpp_vfx_domain_systems.

The sprite batch test verifies twelve stable material batches and bytewise matching of all five weather sprite atlases with real VFS-loaded source data. Direct compiler syntax-only checks passed using actual CMake compiler options for Player window.cpp and Viewport viewport_draw.cpp.

IMPORTANT: Player was not relinked successfully with the newest changes. Concurrent unrelated editing and GTA traffic asset changes in sharedAssets cause CMake to rebuild hundreds of targets and require frequent source-identity registry reconciliation. The old out/q7/northstarcpp_player.exe predates this change. No clean end-to-end Night City launch, GUI screenshots, Editor acceptance, FPS profiling, production dist replacement, commit or push has been done.

Outstanding: persistent physically shaded wetness, integrated puddle GBuffer masks, snow accumulation, GPU depth-collision particles, fog volumes with true ray integration, cloud shadows onto world terrain/buildings, and tall roof/portal visibility. Current ripples are animated transparent grounded VFX sprites only. Provider-neutral D3D12/Vulkan cloud GPU tests are green but they do not prove visual parity with GTA V.

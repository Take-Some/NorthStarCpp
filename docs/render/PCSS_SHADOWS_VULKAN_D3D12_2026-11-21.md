# NorthStarCpp — Native PCSS Soft Shadows (Vulkan + D3D12)
Date: 2026-11-21
Branch/workspace: `C:\Users\Kayla\Documents\NorthStar\NorthStarCpp`
Status: source implemented; hardware PCF/PCSS A/B and selected integration tests pass.

## Reference archive inspected

User-provided `renderer(6).zip` contains 289 archive entries. The relevant read-only reference is `renderer/RenderPhases/RenderPhaseCascadeShadows.cpp`, which exposes toggles for Soft Shadows/PCSS and several penumbra, kernel, weight, threshold, and blocker-search dithering controls.

NorthStar's implementation was written independently in NorthStar's own Vulkan GLSL and D3D12 HLSL. No third-party renderer source, shaders, or binary files were imported or copied into the public engine.

## GPU algorithm

Existing native directional three-cascade shadow maps are reused. In each receiver's fragment:

1. Reconstruct world position and choose a CSM cascade.
2. Project into its light-space UV and normalized orthographic depth. Clamp UV/index and apply normal-/cascade-aware depth bias.
3. **Blocker search:** distribute 8, 12, or 16 Poisson disk samples near the receiver; accumulate only depths nearer than the receiver.
4. No blockers => full sunlight. With blockers, calculate the mean blocker depth.
5. Convert blocker/receiver depth difference to *world metres* using the orthographic shadow-projection depth scale.
6. Convert sun angular radius (tangent) times world separation into projected shadow texels using light-space XY scale and actual map resolution. Clamp softness to configured maximum.
7. **Contact hardening:** for projected radius <= 1.05 texels use the existing inexpensive 3×3 PCF path.
8. **Variable-radius PCF:** otherwise apply a 12, 16, or 24-tap Poisson disk filter. Keep ambient and emission independent from direct-sun shadow visibility.

The same canonical `modules/render/vulkan/shadow_pcss_filter.glsl` is included by the Vulkan deferred, world and YMAT forward shader sources. The material SPIR-V embedding script inlines the canonical GLSL for runtime shaderc Material Graph compilation (which has no filesystem include callback), eliminating repeated shadow algorithms in Vulkan shader variants. Independent D3D12 HLSL uses equivalent stages and sample distribution.

No second shadow renderer or duplicate physics/scene/asset system was introduced.

## Parameters (same for both providers)

Settings are read at renderer-provider initialization. Unset values use the defaults.

| Environment variable | Default | Valid values | Function |
| --- | --- | --- | --- |
| `NORTHSTARCPP_ENABLE_PCSS` | `1` | `0`, `1` | Disabled falls back to 3×3 PCF |
| `NORTHSTARCPP_PCSS_ANGULAR_RADIUS_DEG` | `1.25` | `0.05..5` degrees | Effective area-light angular radius; bigger = softer distant shadows |
| `NORTHSTARCPP_PCSS_MAX_RADIUS_TEXELS` | `12` | `2..24` texels | Filter footprint cap and blocker search budget |
| `NORTHSTARCPP_PCSS_QUALITY` | `2` | `1`, `2`, `3` | Samples: low 8+12; medium 12+16; high 16+24 |

Invalid/NaN/out-of-range values emit a warning and use safe defaults. Win32 native `GetEnvironmentVariableA` is used rather than the C runtime's potentially stale environment cache. Both providers log active CSM/PCSS settings on initialization.

Example PowerShell:
```powershell
$env:NORTHSTARCPP_ENABLE_PCSS = "1"
$env:NORTHSTARCPP_PCSS_ANGULAR_RADIUS_DEG = "1.25"
$env:NORTHSTARCPP_PCSS_MAX_RADIUS_TEXELS = "12"
$env:NORTHSTARCPP_PCSS_QUALITY = "2"
.\out\build\northstarcpp_editor_qt.exe
```

For strict/sharp PCF comparison use `$env:NORTHSTARCPP_ENABLE_PCSS = "0"`. Native CSM requires its own enabled setting: Vulkan deferred and CSM are enabled by default; D3D12 `NORTHSTARCPP_ENABLE_SHADOWS` defaults to enabled. The PCSS quality/profile settings do **not** change the public Render ABI.

## Source changes

- `modules/render/shared/shadow_pcss_settings.hpp`: common typed settings, validation, 16-byte GPU uniform representation.
- `modules/render/vulkan/shadow_pcss_filter.glsl`: independent PCSS blocker search, physical penumbra estimate and varying Poisson PCF.
- `modules/render/vulkan/{deferred_resolve,world,material}.frag`: CSM matrices gain `pcss_filter` vec4 and use canonical PCSS sampler.
- `modules/render/vulkan/{renderer_private.hpp,renderer_device.cpp,renderer_csm.cpp}`: settings, shared CSM uniform upload and diagnostics.
- `tools/dev/embed_vulkan_forward_fog_shaders.py` and CMake: include expansion for shaderc runtime Material Graph and rebuild dependencies for both forward and deferred SPIR-V.
- `modules/render/shared/deferred_hlsl.hpp`: D3D12 PCSS sun sampling, configurable PCF fallback, sunlight-only application, shadow visibility/depth diagnostics.
- `modules/render/d3d12/{renderer_private.hpp,renderer_device.cpp,renderer_pass_deferred.cpp}`: same settings and CBV at aligned offset 432 of existing 512-byte deferred constants.
- `modules/render/shared/gbuffer_semantics.hpp`: `shadow_visibility` and `shadow_depth` diagnostic modes.
- `tests/render_vulkan_shadow_ab.cpp`: GPU PCSS vs PCF and original CSM off/on and rotated-sun A/B.
- `tests/render_d3d12_shadow_pcss_ab.cpp`: a real lit PBR six-vertex receiver + primitive caster; compares off, fixed PCF, PCSS and generates diagnostic shadow visibility/depth frames.
- `tests/render_pcss_settings_smoke.cpp`: settings parsing, toggles, invalid input handling and penumbra-distance monotonicity.
- `engine/northstarcpp/CMakeLists.txt`: shader rebuild dependencies and hardware PCF/PCSS CTest targets.

## Hardware results

Real GPU: NVIDIA Quadro RTX 4000. Captures were collected using the providers' native RenderCapture API, same scene geometry, same camera and lighting between pairs.

| Provider | Pixels differing PCSS vs fixed PCF | Other validation |
| --- | ---: | --- |
| Vulkan | 3745 | CSM on/off and rotated sunlight remain visible/verified |
| D3D12 | 3280 | 8524 pixels changed when CSM enabled vs disabled |

QA filter values deliberately amplified to make the penumbra measurable: `NORTHSTARCPP_PCSS_ANGULAR_RADIUS_DEG=4` Vulkan / `5` D3D12, `NORTHSTARCPP_PCSS_MAX_RADIUS_TEXELS=20`, quality 3. Gameplay defaults are more conservative.

D3D12 initial test used unlit primitive cubes with signed GBuffer roughness < 0 and could not receive shadows by design. The final QA receiver is **explicitly lit PBR** (`unlit=0`, roughness 0.85); the green cube is a real CSM caster.

Captured images on connected Windows machine:
- `out/build/vulkan_shadow_pcf.ppm`
- `out/build/vulkan_shadow_pcss.ppm`
- `out/build/d3d12_shadow_pcf.ppm`
- `out/build/d3d12_shadow_pcss.ppm`
- `out/build/d3d12_shadow_visibility.ppm`
- `out/build/d3d12_shadow_depth.ppm`
- `out/build/vulkan_pcf_vs_pcss.png` — left PCF, right PCSS
- `out/build/d3d12_pcf_vs_pcss.png` — left PCF, right PCSS

The D3D12 side-by-side GPU captures were visually inspected:
PCF has a comparatively sharp, hard-edged cast shadow while PCSS
shows a wider graded penumbra at the shadow perimeter, with hard contact
retained immediately adjacent to the caster. Pixel-difference numbers
are evidence of actual GPU filter changes, not a measured FPS advantage.

The following CTest set PASSED **11/11**, with Vulkan Validation enabled:
```text
northstarcpp_render_pcss_settings
northstarcpp_vulkan_shadow_forward_ab_hardware
northstarcpp_d3d12_shadow_pcss_ab_hardware
northstarcpp_vulkan_full_validation_hardware
northstarcpp_vulkan_sky_material_deferred_0_hardware
northstarcpp_vulkan_sky_material_deferred_1_hardware
northstarcpp_vulkan_sky_material_glsl_contract
northstarcpp_d3d12_csm_hdr_hardware
northstarcpp_d3d12_postfx_shadow_hardware
northstarcpp_render_cascaded_shadows
northstarcpp_qt_terrain_studio
```

Both `render_vulkan.dll` and `render_d3d12.dll`, plus `northstarcpp_editor_qt.exe` and `northstarcpp_player.exe`, successfully rebuilt in `out/build`.

## Known limits

- These PCSS implementations cover **directional CSM**. Dynamic point/spotlight shadow maps and area-light geometry are not introduced.
- Foliage masked-alpha shadow casters and cascaded shadow LOD at very large distances still require separate handling. Vulkan's CSM caster pass currently excludes alpha-masked geometry.
- No multi-frame temporal shadow denoiser or stable blue-noise rotation was added. The deterministic Poisson pattern avoids temporal flicker at the cost of possible low-quality spatial banding.
- `NORTHSTARCPP_PCSS_QUALITY=3` can use more shadow-map texture fetches than PCF; full-game GPU p50/p95/p99 timings are **not yet measured**. Use quality 2 as the default until the representative streaming Landscape benchmark is complete.
- Settings are read on provider creation. Live UI controls / `engine.render.shadows` JavaScript API would require an explicit provider setting extension (not included here).
- Tests validate the specific hardware fixture, not every NorthStar scene and driver.
- Code and binary changes remain local. No commit/push and no production `dist` replacement performed.

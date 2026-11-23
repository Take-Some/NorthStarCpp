# NorthStar Material Graph / GPU parity, P1 increment — 2026-11-22

## Scope and isolation

Implementation in the original NorthStarCpp C++/Qt/GCC engine. It does not
import Unreal Engine code, link Unreal libraries, or depend on Visual Studio.
A/B hardware tests used the same native GPU material-preview scene, asset
fixture, window dimensions and camera, selecting the GPU provider by the
existing `NORTHSTARCPP_RENDER_PROVIDER` environment variable.

## Implementation

| Area | Implemented |
|---|---|
| Unified source budgets | `material_graph_limits::max_nodes=256`, `max_source_bytes=128 KiB`, shared by graph compiler, Function expander/load, precache, editor authoring, clipboard and Content Browser |
| Shader output contract | Nine graph bindings: Base Color, Roughness, Metallic, Emissive, Opacity, Ambient Occlusion, Clearcoat, Sheen, Normal |
| Normal | Tangent-space normal sampled as RGB [0,1] with derivative-derived TBN in both native HLSL and GLSL forward/deferred paths, overrides standalone normal-map slot when connected |
| Typed validation | Normal output rejects Scalar/Vector2 and reports offending graph node ID; Vector3 and Vector4 accepted |
| Forward parity | AO modulates ambient contribution; Clearcoat and Sheen have low-cost forward contributions (not full reference BRDF parity) |
| Deferred parity | Existing GBuffer V2 auxiliary values for AO/Clearcoat/Sheen, Normal through existing normal attachment; unchanged GBuffer semantics |
| Shader packaging | Regenerated Vulkan material and deferred SPIR-V from authored GLSL, no manual edits to generated header definitions |
| Hardware timing | Explicit `Sample GPU Timestamps` in MaterialGpuPreview reads provider GPU timing API. Invalid hardware readings are reported as unavailable and never presented as CPU timings |
| Vulkan async capture | Explicit screenshot command waits (maximum 1500 ms) for capture fence; no per-frame GPU readback stall |
| Vulkan SDR color | UNORM swapchain: encode final shaded material in exact IEC sRGB transfer; leave existing authored sky clear/grade untouched. On SRGB fallback the hardware performs transfer; push-constant flag prevents double-encoding |
| QA capture | Captures PNG+JSON per provider with real frequency-qualified GPU timestamps, and computes deterministic RGB8 MAE/RMSE/brightness plus file hashes |

## Source, shader and output limits

- The original 64-node/32KiB authoring limits are replaced with 256 nodes
  and 128 KiB for the source/expanded CPU graph.
- **These are not unlimited shader budgets**: the material expression
  safety gates still enforce an ~8 KiB expression cap per emitted line and
  16 KiB combined generated shader defines. Large DAGs whose outputs expand
  exponentially must be lowered into a proper SSA/temporary-variable IR
  with CSE before these limits can be raised safely.
- GLSL runtime shader compilation is bounded separately; do not equate
  accepted JSON with guaranteed GPU shader acceptance.
- The Normal output is tangent-space RGB in [0,1], *not* world-space normal
  XYZ, and is a graph override rather than a blend with the texture slot.

## Verified

- GCC builds: `northstarcpp_material_graph_typed_smoke`,
  `northstarcpp_material_graph_hlsl_smoke`,
  `northstarcpp_render_vulkan`,
  `northstarcpp_material_function_gpu_smoke`,
  and `northstarcpp_editor_qt.exe` all linked successfully in this turn
  (an earlier transient locked-editor EXE error was resolved on retry).
- Five Material Graph/Qt/GPU CTest acceptance tests passed.
- `northstarcpp_qt_material_function_gpu` additionally passed under
  `NORTHSTARCPP_RENDER_PROVIDER=vulkan`.
- Native GPU QA now explicitly waits for the requested material revision
  to be staged/drawn, then verifies a material containing Normal, AO,
  Clearcoat and Sheen, not merely its serialized JSON.
- Explicit D3D HLSL compilation of `material_ps` and
  `material_gbuffer_ps` with all nine graph outputs passed.
- Explicit Vulkan `glslc` compilation of forward and GBuffer V2 with
  Normal/AO/Clearcoat/Sheen defines passed.
- `git diff --check` on relevant tracked sources passed.

## A/B GPU preview snapshots

Capture directory:
`out/qa/material_gpu_ab`

Artifacts:
`material_d3d12.png`, `material_vulkan.png`,
`material_d3d12.json`, `material_vulkan.json`,
`comparison.json`, `side_by_side.jpg`, `material_difference.png`.

Both frames were 618x413 pixels; GPU hardware timestamps were marked valid.

| Metric | D3D12 | Vulkan |
|---|---:|---:|
| GPU frame (one completed sample) | 0.157696 ms | 0.099712 ms |
| Opaque GPU | 0.040960 ms | 0.039168 ms |
| Deferred GPU | 0.091392 ms | 0.059264 ms |
| PostFX GPU | 0.025344 ms | 0.000032 ms |
| Mean RGB8 brightness | 49.8663 | 41.2510 |

Before targeted Vulkan material transfer correction:
RGB MAE 33.0573 /255, RMSE 46.0918 /255.
After correction: **RGB MAE 8.66996 /255**, RMSE **10.13458 /255**,
largest per-channel absolute difference **80 /255**. These are real PNG
pixel comparisons from the same GPU fixture, not estimated screenshots.

**Important A/B limitations**: one GPU-frame timing sample is not a
performance ranking. The screenshots still differ; full pixel parity is
NOT claimed. The 8-bit RGB metric includes background/film/color-space
differences, is not a linear-light metric, and is not perceptual SSIM.
To isolate the remaining discrepancy, capture GBuffer albedo, normal,
roughness, material AO, exposure and final tone-map intermediates,
then compare all with matched HDR/SDR feature flags.

## How to rerun capture

From the NorthStarCpp working directory:

```powershell
$env:NORTHSTAR_MATERIAL_QA_CAPTURE_DIR = "$PWD\out\qa\material_gpu_ab"
$env:NORTHSTARCPP_RENDER_PROVIDER = "d3d12"
ctest --test-dir out/build --output-on-failure -R '^northstarcpp_qt_material_function_gpu$'
$env:NORTHSTARCPP_RENDER_PROVIDER = "vulkan"
ctest --test-dir out/build --output-on-failure -R '^northstarcpp_qt_material_function_gpu$'
& tools/qa/compare_material_provider_captures.ps1 -CaptureDir out/qa/material_gpu_ab
```

The screenshots are taken from a GPU frame of the QA preview fixture;
the separate extended-Normal material is staged and GPU-drawn later in
that smoke test. The two captures do NOT establish Normal-map
pixel-by-pixel parity by themselves.

## Remaining P1 / P2

1. DAG shader lowering into typed SSA IR, expression CSE, bounded source
   generation and shader variants with a safe, measured complexity policy.
2. Multi-frame GPU statistics with p50/p95/p99 and warmed/cold PSO
   measurements. Current hardware timing is one-shot.
3. GBuffer/debug-output pixel capture per channel and controlled visual
   comparison on extended Normal, AO, Clearcoat, Sheen and multilayer YMAT.
4. Physically-based forward/deferred lighting consistency; viewport tone
   mapping, exposure and sky grade parity must be measured rather than
   assumed.
5. Material-level instruction/descriptor/texture sample stats from actual
   shader compiler/backend; a frame timer is not per-material cost.
6. Confirm clean production release packaging and final integration into
   KaylaNightCity; targeted tests do not substitute for that project run.

All work was local to the existing project, with no commit, push,
release-package overwrite or Unreal-derived source/assets.

# NorthStarCpp Material Graph — Optimization and GPU Profiling

Date: 2026-11-22. GCC/Qt native implementation, local working tree. Unreal sources are not required.

## Implemented

### Constant propagation and conservative folding
The graph compiler tracks numeric constants by authored node ID and folds the following supported operations: scalar/color/vector2/vector3 literals, type_assert passthrough, one_minus, saturate, abs, floor, ceil, add, subtract, multiply, min and max. The resulting float4 value is emitted as a single SSA literal. Only finite values within the existing literal range [-64,64] are emitted. Other operations, including divide, pow, dot, normalization, trigonometry and texture sampling, deliberately remain GPU operations to avoid cross-platform IEEE/driver discrepancies.

### Commutative CSE
The compiler canonicalizes register ordering for add, multiply, min and max. Different authored wire orders (A+B and B+A) now resolve to the same SSA expression/value. It does *not* reassociate (A+B)+C into A+(B+C), which could change floating-point results.

### Backward dead-code elimination
Once the nine material output bindings have been lowered, a liveness pass walks SSA dependencies backward from the output registers, marks required assignments, deletes unused assignments (including constant-folded operands), and renumbers all remaining registers densely from ns_g0. Register references are rewritten token-by-token, so ns_g1 cannot accidentally match the prefix of ns_g10. The existing shader prefix sandbox still validates sequential declarations and output references.

### Multi-frame device-timestamp profiler
MaterialGpuPreview has a new **Benchmark GPU (64 frames)** control. It renders eight warm-up frames and then collects up to 64 hardware timestamp samples from the active provider, with an explicit maximum of 72 frame draws per request. The UI reports GPU frame p50/p95/p99 and p50 for opaque/deferred passes; invalid samples are excluded and at least 48 valid timestamps are required. The test aborts on material edits or missing GPU. Sampling is requested manually and driven by Qt timers, not a production per-frame stall.

**Interpretation:** the isolated preview contains one authored material on one mesh, but timings include other render work (lighting, sky, render passes, postprocessing). These are *scene/pass-level hardware GPU costs*, not a direct draw-call/material instruction count. Per-material GPU cost still requires timestamp scopes around the actual draw batches, coherent query resolution, PSO identification, and controls for occupancy/cache/warmup.

## Actual validation results

| Acceptance check | Result |
|---|---|
| GNU GCC editor and material GPU smoke executables | PASS |
| Typed SSA compiler, constant folding, DCE and commutative CSE | PASS |
| HLSL actual pixel shader compiler (forward/GBuffer) | PASS |
| Material Function GPU preview | PASS |
| Material Graph authoring/workflow | PASS |
| Five core material CTest cases | 5/5 PASS |
| Hardware GPU stress on D3D12 and Vulkan | PASS: 239-node, 20,980-byte SSA fixture |
| D3D12 64-sample GPU benchmark | PASS |
| Vulkan 64-sample GPU benchmark | PASS |
| GPU image comparison at fixed 618x413 viewport | Exact match with both provider-specific pre-optimizer baselines |

Representative benchmark *preview scene* measurements (one run per backend, not a statistically controlled A/B of driver performance):

| GPU statistic | D3D12 | Vulkan |
|---|---:|---:|
| Frame p50 | 0.244 ms | 0.102 ms |
| Frame p95 | 0.249 ms | 0.105 ms |
| Frame p99 | 0.251 ms | 0.105 ms |
| Opaque p50 | 0.102 ms | 0.041 ms |
| Deferred p50 | 0.081 ms | 0.060 ms |

The editor layout changed after adding the benchmark controls, so the test explicitly restores the viewport's 413-pixel height before capturing screenshots. Both 618x413 captures matched the pre-optimizer SHA-256 hashes for their respective providers. Cross-provider RGB8 MAE remains **8.669963/255** and RMSE **10.134583/255**; this pre-existing difference is not a new regression or proof of cross-provider parity.

## Source locations

- `engine/northstarcpp/modules/material/material_graph.cpp`: constant folding, commutative CSE, reverse liveness/DCE, SSA compaction
- `engine/northstarcpp/modules/editor/qt_material_gpu_preview.hpp` and `.cpp`: multi-frame hardware benchmark UI and sampling
- `engine/northstarcpp/modules/editor/qt_material_function_smoke.cpp`: explicit benchmark acceptance and fixed-resolution screenshot capture
- `tests/materials/material_graph_typed_smoke.cpp`: optimization regressions and typed graph boundaries

## Reproduction (from NorthStarCpp)

```powershell
cmake --build out/build --target northstarcpp_editor_qt northstarcpp_material_graph_typed_smoke northstarcpp_material_function_gpu_smoke
ctest --test-dir out/build --output-on-failure -R '^northstarcpp_(material_graph_typed|material_graph_hlsl|qt_material_graph_authoring|qt_material_graph_workflow|qt_material_function_gpu)$'
$env:NORTHSTAR_MATERIAL_GPU_BENCH = '1'
$env:NORTHSTARCPP_RENDER_PROVIDER = 'd3d12'
ctest --test-dir out/build -V -R '^northstarcpp_qt_material_function_gpu$'
$env:NORTHSTARCPP_RENDER_PROVIDER = 'vulkan'
ctest --test-dir out/build -V -R '^northstarcpp_qt_material_function_gpu$'
```

Screenshot QA: set NORTHSTAR_MATERIAL_QA_CAPTURE_DIR to the absolute `out/qa/material_opt_gpu_ab` path, run each provider, then run `tools/qa/compare_material_provider_captures.ps1`.

## Remaining limitations

- Constant folding deliberately excludes shader/driver-dependent ops and is not an exhaustive mathematical optimization pass.
- The optimizer does not yet track per-instruction shader ALU/texture costs or register pressure from the driver compiler. DXC/driver pipeline and disassembly statistics are needed.
- No controlled FPS, p95/p99 gameplay benchmark on KaylaNightCity has been performed. Reducing SSA instructions does not automatically increase FPS.
- Individual material/draw GPU timestamps remain open; the preview's 64-frame statistics are a useful but narrower hardware measurement.
- Full GBuffer/pixel parity on real multilayer YMAT and a production release build require separate acceptance.

Changes are local only; no commit or push and no release distribution overwrite.

# NorthStar Material Editor — follow-up on UE 5.3.2 parity
Date: 2026-11-23

## Implemented in this increment
- GPU completion signal in `MaterialGpuPreview`; the signal is emitted only after a successful native render (startup and staged material updates).
- The Qt Material Editor transfers the native viewport screenshot into the **selected expression card**, using the existing isolated preview graph and `setNodeGpuPreview`. No CPU-computed shader screenshot or fabricated result.
- Graph mutations invalidate cached expression thumbnails.
- `ExpressionCard` now reserves 204px for GPU preview; the previous 184px minimum clipped the preview tile.
- RGBA/R/G/B/A for Texture Sample were already compiled through typed SSA and validated by the existing graph typed smoke suite; this increment does not duplicate the implementation.

## Verification
- `northstarcpp_qt_material_graph_workflow_smoke` build and execution: PASS.
- `northstarcpp_material_graph_typed_smoke.exe` execution: PASS (including RGBA/R/G/B/A and invalid port checks).
- Direct Ninja compilation of `qt_material_gpu_preview.cpp.obj` and `qt_editor_window_materials.cpp.obj`: PASS.
- Full Qt Editor link (`northstarcpp_editor_qt.exe`): PASS on retry. Earlier transient locks on `physics_jolt.dll` and `libruntime.a` cleared without terminating processes.
- Real hardware D3D12 `--material-function-smoke`: PASS (attributes/layers/static switch, advanced expressions, preflight, function hot reload).
- Real hardware Vulkan `--material-function-smoke`: PASS for the same suites.
- Live visual validation of the selected card thumbnail under user interaction: NOT VERIFIED. Hardware smoke checks material rendering, not this specific UI snapshot path.

## Still outstanding
- P0: automatic GPU thumbnail evaluation of **every** connected or independently computable expression (currently selected node only), with bounded job queue, revision-stable results, cancellation, GPU cache and no visible Preview flicker.
- P0: exhaustive UE 5.3.2 expression registry with typed pin schema and compiler-backed implementation in HLSL/GLSL.
- P1: complete Material Function inputs and multiple outputs, Static Parameter permutations, Material Attributes and Material Layers parity.
- P1: native tab/dock UX parity; platform shader statistics, on-node compiler diagnostics and shader complexity analysis.
- P2: fixed-resolution / DPI / scaling screenshots and visual regression measurements on both editors.

The reference implementation remains for behavior and test comparison only. No UE source was copied. No commit or push was requested.

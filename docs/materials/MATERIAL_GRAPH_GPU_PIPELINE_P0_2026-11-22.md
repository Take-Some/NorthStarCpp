# NorthStar Material Graph / GPU Preview P0 increment
Date: 2026-11-22. Implementation in the native NorthStarCpp working tree.
Compiler: GNU GCC / C++17, Qt 6. No Unreal source or assets copied.

## Changes

### Engine-level temporary node evaluation
- New engine API: `material_graph_node_preview_document(source, nodeId)`
  in `material.hpp` / `material_graph.cpp`.
- Validates the node ID and source size, checks that the node exists,
  traverses the selected expression's dependency DAG (including typed
  Material Function input links), excludes unreferenced expressions,
  constructs a **temporary** JSON graph whose only output is
  `base_color = selected_node`. The normal typed compiler and provider
  still validate/compile the resulting expression. This is not a fake
  thumbnail or string-based expression substitute.
- Source YMAT, original outputs, Material Function sources and project
  assets are never modified by this operation.
- The node preview represents intermediate numeric vectors as a temporary
  Base Color under the preview scene's lighting. It is **not** a
  channel-accurate PBR preview for normals, roughness or AO.

### Native Qt Material Graph
- Added opt-in **Preview Node (GPU)**. Selecting an expression generates
  a temporary graph for the established GPU preview. Untoggling restores
  the full material. The authoring document used by Save stays untouched.
- Compiler errors containing a node ID are displayed as red node borders
  and full-error tooltips, including Function call-site errors. The
  error marker is cleared on subsequent authored edits.
- Function signature mode disables the selected-node GPU option because
  there is no standalone preview material there.

### PBR GBuffer v2 outputs
- Material Graph supports 8 outputs: `base_color`, `roughness`,
  `metallic`, `emissive`, `opacity`, `ambient_occlusion`,
  `clearcoat`, `sheen`.
- The additional three compile to existing GPU macros
  `NS_GRAPH_AO`, `NS_GRAPH_CLEARCOAT`, `NS_GRAPH_SHEEN`.
  These were already implemented in D3D12/Vulkan deferred GBuffer V2
  auxiliary RT and deferred shading. No new dead/unconnected PBR pins.
- Forward-only and GBuffer v1 paths retain their documented defaults.
  Graph-driven tangent-space normal and other unsupported surface
  contracts are still **not** exposed as working pins.

### Incremental GPU preflight
- Reuses the existing 250 ms debounce, background QtConcurrent compile,
  bounded clear-at-limit graph preflight cache, revision
  rejection, and Material Function file watchers.
- Added a **single-flight** rule: only one CPU graph preflight job can
  execute at once per GPU preview. When an edit overtakes it, queue only
  the latest revision and discard the stale result.
- Identical material descriptor submissions do not start another job.
- Added measured CPU preflight duration (milliseconds), genuine compile
  job count and cache-hit count in `materialPreviewCompileStats`.
  These are CPU metrics **not GPU shader duration or frame timings**.
- Staging errors also reach the existing Material Graph diagnostic link.

## Acceptance and limits

Targeted smoke tests:
- `northstarcpp_material_graph_typed`: node DAG isolation (including an
  unrelated missing Material Function), 8 outputs, unknown preview node
  rejection
- `northstarcpp_material_graph_hlsl`: compiler HLSL contract
- `northstarcpp_qt_material_graph_authoring`: existing Qt authoring
- `northstarcpp_qt_material_graph_workflow`: selected-node isolation,
  unchanged authoring outputs, actual compiler diagnostics/markers
- `northstarcpp_qt_material_function_gpu`: actual native GPU draw,
  isolated-expression staging, 8-output staging, YMAT unchanged,
  Function hot-reload/recovery and CPU preflight telemetry

**Still open:** end-to-end pixel-comparison across D3D12/Vulkan in
representative multilayer scenes; node-level mapping of arbitrary
driver HLSL/GLSL compile errors that lack engine node IDs; real
backend GPU timing/descriptor/instruction counts; the conservative
64-node/32 KiB graph budget; graph-driven normal output and full
forward parity; stress testing under hundreds of rapid revisions.

These changes are local only; no commit, push or replacement of the
production release distribution.

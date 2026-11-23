# NorthStarCpp — Material Graph SSA/CSE compiler

Date: 2026-11-22. Focused implementation and actual native-GPU QA completed.
This does not assert complete parity with Unreal Engine.

## Problem fixed

The original material compiler recursively embedded children as text in every
parent expression. Shared subgraphs in diamond-shaped DAGs therefore grew
exponentially despite the authored graph containing only a few dozen nodes.
The former safeguards imposed a 16-KiB total shader-source ceiling and an
8,192-byte limit per recursively expanded expression.

## New architecture

- Material Graph now lowers into a typed SSA list. Each instruction stores
  its logical vector width (Scalar / Vector2 / Vector3 / Vector4), source
  opcode, local shader register and a non-recursive RHS expression.
- Node memoization eliminates repeated traversal. Structural CSE uses
  (logical width, normalized lowered RHS) as the equivalence key, so distinct
  authored IDs with equivalent computations share one GPU value.
- The GPU execution ABI retains float4/vec4 wire values. A single
  NS_GRAPH_EXEC(p) macro declares the ordered local SSA values at the start
  of each pixel shader; the nine output macros refer to already-defined
  locals. No output includes a recursively expanded expression tree.
- Both HLSL pixel shader entry points (forward and GBuffer) execute the
  same SSA program. The graph Normal is passed into the TBN helper,
  preserving Normal in both paths without leaking SSA-local variables.
- Vulkan consumes the same validated HLSL-like program through the already
  existing whitelisted HLSL-to-GLSL translator, which maps float4 to vec4,
  lerp to mix, and Texture2D.Sample to texture().
- Strict runtime validation checks ordered float4 assignments, declared
  register references, expression identifier and punctuation allowlists,
  bounds, and output-to-register mapping. Malformed or injected SSA source
  is rejected. Older expression-only graph output macros remain accepted.
- Fixed graph complexity accounting: the counter advances only for unique
  reachable nodes, never on repeated references to memoized nodes.
- Increased dependency-depth support to the configured maximum graph
  node count for real 256-node chains.

Example authored DAG:
  a := color(0.2,0.4,0.6)
  b := color(0.2,0.4,0.6) // different authored ID, same value
  c := add(a,a)
  d := add(b,b)
  base_color := multiply(c,d)

Example resulting SSA, formatted for readability:

~~~hlsl
float4 ns_g0 = float4(0.2,0.4,0.6,1);
float4 ns_g1 = (ns_g0 + ns_g0);
float4 ns_g2 = (ns_g1 * ns_g1);
#define NS_GRAPH_BASE(p) (ns_g2)
~~~

The implementation serializes SSA statements into the single
NS_GRAPH_EXEC(p) macro rather than the separate lines shown above.

## Compilation budgets

| Restriction | Now |
|---|---:|
| Material graph source nodes | 256 |
| JSON authoring/source/function expansion | 128 KiB |
| Compiled SSA shader prefix | 64 KiB |
| SSA instructions | 256 maximum |
| RHS expression size per instruction | 8,192 bytes |
| Vulkan shaderc expanded GLSL source | 128 KiB |
| Graph output bindings | 9 |

64 KiB is a deliberate safety bound, not an unlimited shader size.
Large authored graphs are accepted only if their linearized SSA fits
the configured byte and GPU compilation budgets.

## Actual tool verification

- Rebuilt successfully with GCC/MinGW: material graph typed test,
  material graph HLSL test, D3D11/D3D12/Vulkan native render DLLs,
  Qt Material GPU smoke executable, Qt Editor and Player.
- Five selected CTest cases passed: typed graph, actual HLSL pixel
  shader compilation, Material Function/GPU, graph authoring, graph workflow.
- Structural CSE test: two duplicate colors and two duplicate additions
  collapse into only three SSA temporaries across multiple output pins.
- A repeated diamond DAG of depth 30 passes without exponential strings.
- A genuine chain of 256 connected nodes compiles successfully.
- A 239-node connected graph generates **20,980 bytes** of shader SSA,
  exceeding the former 16-KiB limit; material_ps and
  material_gbuffer_ps compile on the actual Windows HLSL compiler.
- GPU stress mode with the 239-node, >16-KiB material passed native
  shader creation, staging and draw in D3D11, D3D12 and Vulkan.
- Texture2D.Sample is accepted by the strict SSA validator;
  a tampered SSA declaration is rejected.
- Identical 618x413 screenshots recorded after the compiler change:
  D3D12 PNG and Vulkan PNG hashes EACH MATCH their pre-change baseline.
  No visual regression was detected on this test scene.

Capture artifacts: out/qa/material_ssa_gpu_ab.
Cross-provider MAE remains 8.669963 /255 and RMSE 10.134583 /255;
visual parity between D3D12 and Vulkan has NOT been achieved.
Single hardware GPU frame-timestamp samples are not a per-material
cost or an A/B performance conclusion.

## Reproduction

~~~powershell
cmake --build out/build --target northstarcpp_editor_qt northstarcpp_render_d3d12 northstarcpp_render_vulkan
ctest --test-dir out/build --output-on-failure -R 'material_graph_(typed|hlsl)'
$env:NORTHSTAR_MATERIAL_STRESS_IR='1'
$env:NORTHSTARCPP_RENDER_PROVIDER='d3d12'
ctest --test-dir out/build --output-on-failure -R 'qt_material_function_gpu'
$env:NORTHSTARCPP_RENDER_PROVIDER='vulkan'
ctest --test-dir out/build --output-on-failure -R 'qt_material_function_gpu'
$env:NORTHSTARCPP_RENDER_PROVIDER='d3d11'
ctest --test-dir out/build --output-on-failure -R 'qt_material_function_gpu'
~~~

For pixel capture set NORTHSTAR_MATERIAL_QA_CAPTURE_DIR to the absolute
out/qa/material_ssa_gpu_ab directory and rerun each GPU provider, then call
tools/qa/compare_material_provider_captures.ps1.

## Follow-up

1. Optimizer: semantic constant folding, commutative canonicalization,
   strength reduction, dead-code elimination and liveness-aware packing.
2. Actual shader statistics (instructions, samplers, registers, PSO
   compile time) and amortized CPU compilation caching.
3. Hardware timing p50/p95/p99 with warmed PSOs and controlled A/B runs;
   frame GPU timestamps must not be represented as material-specific cost.
4. GPU channel-by-channel image comparison including Normal, coat/sheen,
   GBuffer auxiliary data, HDR exposure and tone mapping.
5. Project-scale acceptance in KaylaNightCity, production packaging and
   complete clean-build verification.

Changes are local; no commit or push was executed.

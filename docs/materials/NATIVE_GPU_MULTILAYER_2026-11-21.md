# NorthStarCpp Native GPU Multilayer Materials — 2026-11-21

## First-class engine resources (not RED4-only)

Native XML YMAT v2 already stores ordered named layers. The material loader
now retains TWO representations:
- `MaterialDefinition::gpu_layers` — unflattened, shared RGBA8 GPU array
  slices, one slice per layer in each of six texture arrays; and
- `MaterialDefinition::textures[5]` — legacy precomposited PBR maps
  for compatibility with the unmodified render providers.

Each layer keeps its stable ID, tint, roughness, metallic, opacity, UV
scale and offset, mask channel and blend mode (mix, add, multiply). The
pixel shader evaluates layers directly; GPU instancing can reuse immutable
indexed geometry and six GPU array resources across differing instances.

## Provider-neutral ABI

Public C header:
`engine/northstarcpp/modules/api/include/northstarcpp/render_material_layers_api.h`

- `NorthStarMaterialLayerParams`: 64-byte shader-visible POD, including
  per-layer PBR/UV/mask settings.
- `NorthStarMaterialLayerTextureArray`: width, height, RGBA8 slices,
  data size, source bytes supplied synchronously by the host.
- `NorthStarMaterialLayerStack`: immutable texture-array set and ordered
  default layer parameters.
- `NorthStarRigidLayerInstance`: an existing immutable
  `NorthStarRigidInstance` + optional stack and overrides.
- `NorthStarRenderRigidLayersApi::set_instances_v2`: optional ABI
  `NORTHSTARCPP_RENDER_RIGID_LAYERS_MODULE_ABI`; existing render ABI and
  five-texture v1 ABI are **unchanged**.

A D3D12 provider exposes capability `gpu_multilayer_materials` and
compiles dedicated GBuffer and CSM pipelines using Texture2DArray t6..t11,
per-instance 64-byte layer parameters at t12, and rigid matrices at t5.
Compatible mesh/range/texture arrays are grouped into indexed instance
draws even when per-entity colors, UV, metallic or mask factors differ.
UVs and masks are evaluated directly in the pixel shader, not baked.

## Native YMAT source (XML)

Use standard YMAT v2 authoring, where `mask` is an existing native YTD
entry or exported RED4 `.masklist@N` reference:

```xml
<Layers>
  <Layer id="base" base_color="1,1,1,1" roughness="0.75"
         metallic="0.0" blend="mix"/>
  <Layer id="coating" base_color="0.8,0.2,0.1,1" roughness="0.2"
         metallic="0.9" opacity="0.75" blend="mix"
         mask="Materials/metal.masklist@1" mask_channel="r"
         scale_u="2" scale_v="2">
    <Textures>
      <Texture slot="normal" ref="textures/coating_normals.ytd@normal"/>
    </Textures>
  </Layer>
</Layers>
```

The above is the `Layers` segment inside an XML YMAT material library;
it is not an independent YMAT document.

## Per-entity overrides

The public C++ `Viewport` API now supports:

```cpp
NorthStarMaterialLayerParams p = /* layer defaults */;
p.factors[2] = 0.35f; // opacity
viewport.set_material_layer_override(entityId, "coating", p);
viewport.clear_material_layer_overrides(entityId);
```

The layer ID is matched against original MaterialDefinition layers. This
only alters the entity's GPU parameter buffer; immutable mesh VB/IB and
texture-array resources remain shared. Overrides are cleared on project
asset remount. Material Instance assets already resolve parent stacks and
layer overrides on load, independently of this runtime C++ API.

## Validation

- Engine material-array packing / mask channel and values: PASS.
- Per-instance override dispatch while sharing all six textures: PASS.
- HLSL vertex and GBuffer shader compilation (legacy, native layered,
  GBuffer v2): PASS.
- Runtime XML YMAT, Material Instance, RED4 exported-mask VFS: PASS.
- D3D12 WARP real GPU ABI, upload, two instances, updates and
  malformed override rejection: PASS, using a separately linked test DLL
  while the original DLL was locked by another process.

## Constraints / next work

- Direct binary RED4 CR2W `.mlmask` decoding and RED4 `.mlsetup` /
  `.mltemplate` translation are **not** implemented. The supported RED4
  import remains WolvenKit `.masklist` with its exported RGBA masks.
- Native GPU direct-layer shading is presently D3D12 **opaque rigid mesh**
  only. D3D11/Vulkan, skinned materials, masked/translucent layers use
  the established precomposed fallback. GPU-driven Hi-Z/indirect-draw
  dispatch for the new material pass needs separate parity work.
- D3D12 GPU array dimensions are validated against hardware API constants
  (2048 array slices, 16384 x 16384 pixels per slice). Host-side array lengths are checked
  for real address-space overflow; there is no artificial aggregate
  256 MiB limit per material or per scene.
- D3D12 stages new texture arrays using a rolling 64 MiB staging-memory
  *window*. Each completed batch waits for a copy fence before freeing
  the temporary UPLOAD heaps; GPU texture residency remains intact. A
  single array larger than the window is also accepted. Cached textures
  commit only after their upload fence, avoiding cache poisoning on error.
- Cold texture-array cache entries are reclaimed after at least 120
  unused submission epochs, with a periodic fence-safe sweep. If the
  native D3D12 submission still fails (e.g. device VRAM exhaustion), the
  Viewport logs a warning and attempts the retained baked-PBR render path
  once rather than repeatedly raising the same GUI error.
- QA regression includes 384 MiB across 48 logical arrays in the staging
  scheduler test and a real D3D12 WARP submission of over 80 MiB of
  unique texture arrays, forcing multi-batch uploads.
- Current material-upload validation and single-buffered draw submission
  can add CPU sync and texture hashing overhead. Do not assume FPS uplift.
  Add residency keys/generations, async texture uploads, mip-chain/BCn
  compression, frame-fence retirement, GPU timings and visual A/B tests
  before declaring production-performance parity.
- No full editor UI or public JavaScript `engine.material` bindings yet;
  this first phase exposes C++ and render-provider C APIs.

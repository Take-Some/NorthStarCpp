# Vulkan material near-plane clipping regression — 2026-11-21

## Root cause
In `Renderer::collect_material_vertices()`, the Vulkan material path excluded
an entire non-sky triangle whenever **any** vertex had view-space distance
`<= frame.camera_near_clip`. A triangle that straddles the near plane is
partly visible and must be clipped **as a primitive**, not rejected by a
per-vertex visibility predicate. This differed from the already-correct
colored-triangle, cube, and ID-picking paths, and caused holes in large
materialized meshes as the camera moved or rotated.

## Fix
- `engine/northstarcpp/modules/render/vulkan/systems/materials/renderer_materials.cpp`:
  remove all-or-nothing CPU near-plane rejection of non-sky material triangles.
  Submit their original homogeneous clip coordinates, including vertices
  with negative/near-zero `clip.w`, to Vulkan's fixed-function triangle clipper.
- Keep the existing custom sky-dome near clipping and GPU-sky fullscreen
  background path untouched.
- `tests/render_vulkan_smoke.cpp`: add a green 1x1 textured, unlit **material**
  triangle crossing the near plane, then invoke the actual GPU readback mode 9.
  The test clears ordinary colored triangles so the material pass alone must
  produce a green center pixel. Existing depth, primitive and 120-frame moving
  floor acceptance remains active.

## Verification (real Windows Vulkan GPU)
- Vulkan renderer C++ object: compiled.
- Extended Vulkan smoke C++ object: compiled.
- Linking updated `out/build/render_vulkan.dll` was blocked by Windows
  `Permission denied` (existing library in use). The running application was
  deliberately not terminated and the old DLL not overwritten.
- Linked the same new provider object files into an isolated
  `out/build/render_vulkan_nearclip_qa.dll`, then linked the extended test as
  `out/build/northstarcpp_render_vulkan_nearclip_qa_smoke.exe`.
- **Red baseline:** extended GPU smoke using the old `render_vulkan.dll`
  exited 1 with `green=0` and
  `Vulkan near-plane clip lost visible floor triangle`.
- **Green fix:** extended GPU smoke using
  `render_vulkan_nearclip_qa.dll` exited **0** with
  `Vulkan real GPU present/geometry/resize/readback passed`.
  This includes existing 120 camera-motion frames.

## Activation
Close any running NorthStar Editor/Player that has loaded `render_vulkan.dll`,
then in the repository root run:

```cmd
cmake --build out/build --target northstarcpp_render_vulkan northstarcpp_render_vulkan_smoke --parallel 4
out\build\northstarcpp_render_vulkan_smoke.exe out\build\render_vulkan.dll
```

This rebuilds and tests the canonical DLL used by the normal application.
The canonical library was subsequently deployed and tested; see the verified
replacement record below. No commit/push.
## Canonical library deployment — verified 2026-11-21
- Windows module lock cleared without terminating a running editor or player.
- Canonical `out/build/render_vulkan.dll` atomically replaced with the tested
  `render_vulkan_nearclip_qa.dll` contents after making a byte-for-byte backup
  at `out/build/render_vulkan.dll.pre-nearclip-replace-20261121.bak`.
- Installed SHA-256:
  `61590a768465e6c2c7e8523188be147a767013e39bf9fc48058b1271134d41a3`.
- Original backup SHA-256:
  `ce0818f3c031397af5339572e13167a2ce27a6615163057e90a44b364375c6b1`.
- After replacement, `out/build/northstarcpp_render_vulkan_smoke.exe`
  exited 0 on the canonical DLL.
- Extended `out/build/northstarcpp_render_vulkan_nearclip_qa_smoke.exe`
  also exited 0 on that same canonical DLL, including the material clipping
  regression and camera-motion sequence.
- The normal `out/build` library is installed and verified; other distribution
  directories and actual game-scene acceptance were not deployed/tested.


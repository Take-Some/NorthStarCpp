# KaylaNightCity P0 — Player and Asset Pipeline diagnostics

Date: 2026-11-22. Source tree: NorthStarCpp (GNU GCC 16.2.0, CMake/Ninja).
Status: **partial implementation, targeted tests PASS; runtime release gates OPEN**.
No Unreal Engine source was incorporated. No commit, push or reset performed.

## Engine changes

- `modules/host/shared_assets.cpp`: traverse material surface bindings,
  `Material.layers[*].textures`, and `layer.mask_reference` when resolving
  dependencies; show missing reference with model/material/layer/slot context.
- `shared_assets.cpp` inventory: keep scanning after a malformed file,
  and use the same metadata-skipping decoder as runtime for NEF16/NVRM
  drawable assets. The previous path tried to interpret binary metadata
  as JSON, producing false `expected value` failures.
- `modules/host/asset_list_file.hpp`: raise the specifically extended
  YTD inflated-body ceiling from 256 to 512 MiB to support actual compressed
  large imported texture dictionaries; keep NEF8 structural/hash checks.
- Limit inventory residency: retain YTD entry **names** and YDR material
  references, not all decoded texture and geometry buffers.
- Separate `Inventory.invalid_assets`,
  `optional_missing_references`, and required missing references.
  `--check-shared-assets` reports each category; optional missing YMATs
  explain the neutral PBR fallback rather than silently counting as valid.
- `tools/v8_provider_sidecar/v8_worker.js`: preserve the JS function's
  `.call` and `.bind` helpers, but retain the legitimate nested native
  `engine.ui.documents.apply`. Regression tests exercise both contracts.
- Added `tools/qa/replay_kaylanightcity_p0.py` for isolated, timestamped
  QA evidence; short captures are explicitly diagnostic, not release proof.

## Native inventory from KaylaNightCity/assets

The successful diagnostics scan after the change reported:

- 864 material entries, 71 drawable entries, 229 native texture entries.
- 433 model/material references resolved, 830 material texture references
  resolved in the audited VFS root.
- 0 **required** missing references in that scoped scan, and 23
  **optional** YMAT references absent, predominantly Mahir Supron.
- 2 remaining 'invalid' `.skeleton.ymt` paths. Their contents begin
  with `<?xml` and `<Skeleton`, i.e. source XML sidecars, **not** native
  NEF8 skeletons. Production source-versus-runtime classification needs
  an explicit decision; do not silently treat them as valid YMT.
- Earlier scan incorrectly marked 76 resources invalid; the revised
  scanner reduced that to 2 without rewriting any source game assets.

WARNING: A successful metadata/reference inventory does **not** prove
texture residency, completed GPU material bindings or pixel correctness.
Real D3D12 Player logs still report neutral fallback materials for
Mahir Supron, and missing Ellie/Isaac YDD meshes.

## Targeted tests (locally passed after GNU rebuild)

- `northstarcpp_material_dependency_diagnostics` PASS.
- `northstarcpp_v8_proxy_invocation` PASS.
- `northstarcpp_v8_entity_event_abi` PASS.
- `northstarcpp_script_service_override` PASS.
- `northstarcpp_scripting_abi` PASS.
- `northstarcpp_scripting_reject_incompatible` PASS.
- `northstarcpp_asset_dependency_registry` PASS.
- `git diff --check` on the modified source paths: PASS.

The historical full `northstarcpp_material_resources` CTest was
**not** accepted: its bundled sharedAsset fixture currently lacks
`characters/abby/materials/abby.ymat`.

## Real Player D3D12 profiling

- Full goal **1000 frames**: exit 0, only **89 frames captured**, so FAIL.
  No `0xC0000005` was recorded on that run.
- Follow-up short goal **120 frames**: exit 0, only **50 frames captured**,
  so FAIL. No `0xC0000005` was recorded on that run.
- The 89-frame first capture reports `geometry_copy_bytes=27099116928`
  in the rendering stage, `frame_cpu_wall.p50=302.0837 ms`,
  and `gpu_frame.p50=65.9533 ms`. These are instrumented samples of a
  heavy startup, not verified steady-state FPS or end-to-end VRAM totals.
- Early process exit with success exit code remains unexplained. Do not
  mark the previous 1000-frame crash solved. Capture explicit quit cause
  and a symbolized dump when one occurs.

QA outputs: `out/qa/timecycle_nightcity` and the independent timestamped
`out/qa/kaylanightcity-p0-*` folders.

## External workspace blocker

The project root `C:\Users\Kayla\Documents\NorthStar\Projects\KaylaNightCity`
was present during the first audit and replays, then absent from the
Projects directory at the final check. No further gameplay replay was
started after detecting the missing source project path. Restore/locate
that project before additional end-to-end tests; do not create a fake
replacement or claim the actual game is validated.

## Next gated actions

1. Locate the canonical KaylaNightCity project without moving/copying or
   overwriting content. Restore real scene-based Player QA.
2. Add provenance-tagged quit/WM_CLOSE diagnostics to identify why frame
   capture ends at 50/89 instead of the target.
3. Investigate repeat geometry copies (immutable buffers, mesh/instance
   residency and per-frame submission) with a measured controlled replay.
4. Resolve the 23 optional YMAT dependencies, the two XML skeleton
   source assets, and missing NPC meshes through the native cooking pipeline.
5. Run a real **1000-complete-frame** D3D12 and Vulkan acceptance,
   verify pixel/material bindings, inspect crash dumps, then consider P0 closed.

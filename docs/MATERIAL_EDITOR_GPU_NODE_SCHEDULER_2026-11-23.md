# NorthStar Material Editor: GPU Node Preview Scheduler
Date: 2026-11-23

## Implemented
- Automatic expression preview through a second independent native GPU Preview surface. The visible lit PBR Preview and original project YMAT stay untouched.
- Serial job scheduler, 320 ms debounce, selected-expression priority, epoch-based logical cancellation, 11-second per-job deadline, and real engine.render GPU frame readback into each graph card.
- Bounded 24 MiB QCache LRU of 160x110 GPU thumbnails keyed by SHA-256 of isolated graph, material and render provider; geometry-only graph layout coordinates are excluded.
- Cache invalidation on edits and file changes of referenced Material Functions and textures. Invalid expressions are marked skipped rather than replaced with fabricated thumbnails.
- Legacy material node baker delegates to unified scheduler.

## Shared registry / compiler
- New Qt-independent material_expression_registry.hpp defines numeric/attribute types, standard pin shapes, palette entries and HLSL-to-GLSL aliases.
- Qt palette and generic pins and types use the registry; SSA validates operation IDs; Vulkan aliases lerp->mix and frac->fract come from the same source.
- Five new compiler-supported operators: Length, Distance, Cross, Step, Smoothstep, including width checking, SSA/HLSL/GLSL paths and strict shader-token allowlist updates.

## Verified
- Full northstarcpp_editor_qt executable build: PASS.
- Qt Material Graph workflow test, including new expression palette entries: PASS.
- Typed Material Graph SSA regression, including new operations, invalid type rejection and Texture Sample channels: PASS.
- Hardware D3D12 GPU scheduler, cache, cancellation, expression thumbnails, advanced expressions, Attributes/Layers/Static Switch, Material Function hot reload: PASS.
- Hardware Vulkan: same suites PASS.
- Tracked-file git diff --check: PASS (line-ending warnings only).

## Limitations
- Uses an off-desktop native HWND for the second GPU context, rather than a headless render-target API or batched GPU atlas; large graph throughput and readback stalls need benchmarking.
- Only compiler-valid isolated expressions receive GPU thumbnails. 256-node GPU load and visual pixel-diff regression are not yet validated.
- This is a NorthStar expression subset, not full UE 5.3.2 Material Expressions compatibility; production parity and extensive dock/UI and shader-complexity comparisons remain open.
- Pre-existing unrelated uncommitted changes preserved; no commit/push.

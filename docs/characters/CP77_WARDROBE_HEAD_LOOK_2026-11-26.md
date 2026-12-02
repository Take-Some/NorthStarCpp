# NorthStar — CP77 wardrobe expansion and head-look parity (2026-11-26)

## Verified outcomes

- The original game installation at `C:\Games\Cyberpunk 2077` was read-only throughout.
- RED4 archive source inventory covers 18,688 depot resource paths. Two controlled batches recovered 18 independent source GLB meshes.
- 653/653 referenced original material dependencies extracted and verified, 410 decoded CR2W documents. Original 36 hair profiles retained in NorthStar native YMAT/YTD.
- 26 native YDD/NEF8 wardrobe candidates created (18 source meshes, 8 garment appearance variations). All 26 have `candidate=true` and `nativeVisualAccepted=false`.
- NorthStar wardrobe now has 85 independent items, 11 accessory bundles and 6 base prefabs.
- Materials use source colorScale, normal-map decoding, UV repeat and first-layer PBR only. Full RED4 MLMask blending and dynamics are **not** supported.
- Versioned material library `characters/wardrobe/materials/mass_import_v2_qa/appearance.ymat` avoids mutating the identity of the previous V1 catalog `mass_import_qa/appearance.ymat`. Last published V1 asset hash validated against registry; production asset pipeline packed 879 assets successfully.

## Native head-camera synchronization fix

C++ `viewport_posture_ik.cpp` derives neutral face-forward from actual bind-pose head and eye bones (e.g. RED4 local -Z). JavaScript `player_visual.js` forwards `Camera.angles()` to LookAt throughout locomotion rather than substituting travel heading and zero pitch. Body remains driven by Jolt and clips, while the head follows bounded/smoothed camera angles. Ragdoll gating unchanged.

### Regression evidence

- `cmake --build out/build --target northstarcpp_viewport_skeletal_pipeline_smoke -j 2`: PASS.
- `out/build/northstarcpp_viewport_skeletal_pipeline_smoke.exe --cp77-look C:\Users\Kayla\Documents\NorthStar\NorthStarCpp\engine\northstarcpp\resources\sharedAssets`: PASS on actual female_urban_01 skeleton, eye-gaze right x=+0.054, left x=-0.054, up y=+0.090, down y=-0.003.
- `node tests/character_head_look_smoothing_smoke.cjs`: PASS; 30/60/120Hz, 4-direction tracking, moving camera pitch, ADS, reverse and ragdoll gates.
- `node tests/character_wardrobe_smoke.cjs`, `node tests/character_population_smoke.cjs`, `node tests/character_forward_facing_smoke.cjs`: PASS.
- Registry structural QA: PASS 85 items; 26 candidates; 36 profiles; 653 dependency references.
- Real runtime GPU screenshot/interactive visual acceptance **not performed**. Full project player/editor build **not attempted**; only viewport targeted test and NSP asset packing compiled.

## Reproduce import

```powershell
python -m tools.qa.extract_cp77_wardrobe_batch
python tools/qa/recover_cp77_wardrobe_dependencies.py --extract --convert --until-closed
python -m tools.qa.cook_cp77_mass_wardrobe
python -m tools.qa.cook_character_wardrobe
cmake --build out/build --target northstarcpp_viewport_skeletal_pipeline_smoke -j 2
node tests/character_head_look_smoothing_smoke.cjs
```

## Remaining work

- GPU QA on actual playable human models with camera in FPS/TPP and body/yaw bases.
- Full multilayer shader correctness: source MLMask, microblends, material tiling and tints across all layers, separate materials for hair cap/cards.
- Extended strand skeleton dynamics, cloth collision/body masking, visual thumbnails and validated catalog promotion.
- No commit, push, nor deployment performed; prior unrelated working-tree changes deliberately untouched.

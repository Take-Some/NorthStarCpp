# NorthStar CP77 Mass Appearance Import — 2026-11-26

Original installation `C:\Games\Cyberpunk 2077` is read-only. Staging resides under `C:\Users\Kayla\Documents\NorthStar\TMP\CP77WardrobeRegistry`.

## Completed

- 18,688 source registry entries; 8 source-backed LOD1 geometry imports converted to native YDD/NEF8 QA candidates.
- 282/282 RED4 material dependency references extracted; 36 original hair profiles baked as 512px masked PBR cards.
- Native clothing YMAT/YTD uses source MLSetup first layer, not complete RED4 blend masks.
- `wardrobe/repository.json`: 67 independent items; new 8 items remain `candidate=true`, `nativeVisualAccepted=false`.
- Existing default NPC population excludes new candidates; deterministic JS wardrobe and population smoke tests pass.

## Reproduction

```powershell
python tools/qa/index_cp77_wardrobe_sources.py
python tools/qa/recover_cp77_wardrobe_dependencies.py --extract --convert --until-closed
python -m tools.qa.cook_cp77_mass_wardrobe
python -m tools.qa.cook_cp77_hair_profiles_registry
python -m tools.qa.cook_character_wardrobe
node tests/character_wardrobe_smoke.cjs
node tests/character_population_smoke.cjs
```

## Remaining validation

WolvenKit CLI withMaterials=true still errors despite local DepotPath; custom NorthStar dependency resolution works with WolvenKit geometry-only export. Full multilayer mask, tint, microblends, LOD GPU parity, hair physics, cloth fitting, thumbnails and character customization editor remain unimplemented or unverified. No C++ build, GPU visual QA, git commit or push was done. Do not publish extracted copyrighted source assets without appropriate rights.

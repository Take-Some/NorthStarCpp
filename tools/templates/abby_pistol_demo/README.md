# NorthStar Female Urban Pistol Demo

The directory retains the historical name `AbbyPistolDemo` for compatibility.
The active avatar is now **female_urban_01**. The old Abby prefab is unsupported.

## Native character

- Prefab: `prefabs/characters/female_urban_01.nprefab`
- Profile: `characters/female_urban_01/character.xml`
- Model: `characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd`
- Skeleton: `characters/humanoid/skeletons/female_base.ymt`
- PBR materials: `characters/humanoid/variants/female_urban_01/materials/urban.ymat`
- Textures: `characters/humanoid/variants/female_urban_01/textures/urban.ytd`
- Animation library: `characters/humanoid/variants/female_urban_01/animations/animations.xml`

The model contains 11 sections, 7,292 vertices and 12,402 triangles.
The 77-joint source palette is mapped onto 71 native joints; influences
from 16 helper joints were redirected to anatomical parents. The new
materials and textures (skin, jacket, pants and boots) are authored within
NorthStar, **not extracted original materials**.

## Current animation coverage

The imported variant has `idle`, `walk_talk_back` and
`walk_talk_right` YCD clips. The last clip is provisionally used as the
walking state. Natural forward walking, sprinting, reload motion, contact
IK and correct aiming must still be implemented and visually validated.

## Gameplay

The generic Pawn, CharacterMotor, PlayerController and Camera remain
separate from the reusable visual prefab. The pistol is a separate
`prefabs/weapon/pistol.nprefab` resource. The new rig uses the
`WeaponRight` attachment joint; the weapon grip requires calibration.

## Checks

```bat
python tools\create_abby_pistol_demo.py --verify
python -m unittest tests.test_female_urban_prefab_migration tests.test_character_switch_lab -v
node tests\native_female_character_prefab_smoke.cjs
node tests\character_switch_lab_api_smoke.cjs
```

Original scenes were backed up in
`out/qa/female_urban_prefab_migration_backups/`. Hardware GPU
deformation and gameplay visual acceptance have not yet been completed.

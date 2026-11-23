# NorthStarCpp — Unified Character Prefab and Animation Manifests

Date: 2026-11-19. Repository-owned asset migration.

## Authoritative layout and ownership

`engine/northstarcpp/resources/sharedAssets/` is the authoritative VFS
location. A character prefab `prefabs/characters/<id>.nprefab` resolves
`characters/<id>/character.xml` by its stable identifier.

```text
sharedAssets/
├── prefabs/characters/
│   ├── abby.nprefab
│   ├── ellie.nprefab
│   └── isaac.nprefab
├── characters/
│   ├── abby/
│   │   ├── character.xml
│   │   ├── models/abby.ydd + abby.ymt
│   │   ├── materials/abby.ymat
│   │   ├── textures/abby.ytd
│   │   └── animations/animations.xml + native YCD dictionaries
│   ├── ellie/
│   │   ├── character.xml
│   │   └── animations/animations.xml + native ICE source index
│   └── isaac/
│       ├── character.xml
│       └── animations/animations.xml + native ICE source index
└── animations/
    ├── common/animations.xml
    └── weapon/pistol/animations.xml + military-pistol.ycd
```

Each `Character` v1 XML supplies model, skeleton, material,
texture dictionary, character-owned AnimationLibrary, animation state
names and optional locomotion parameters. `Resources.nativeSourceIndex`
and an `AnimationLibrary/NativeSources` entry may refer to imported
ICE source indexes, but they are metadata, **not playable YCD clips**.

The current catalog treats `characters/ellie/animations/native/index.xml`
and the corresponding Isaac index as `playable="false"`. In the latest audited workspace state these two libraries expose **zero
playable YCD clips**. They are staged character assets, not ready for an
animated player. This audit **does not certify** skeleton retargeting,
IK quality, ICE decoding, or animation-pose parity.

## Runtime: one XML profile for Player and Prefab

- `api/character/services.js`: `CharacterPrefabProfile.load(prefab)`
  resolves and validates the character XML, includes shared animation
  catalogs, rejects dangling animation states and maps locomotion
  to the CharacterController's tuning fields. The PlayerService and
  CharacterService consume the same result and merge explicit project
  instance overrides.
- `api/scene/Prefab.js`: `Prefab.instantiate` uses that same XML
  profile for the primary skeletal animation when the SDK provides
  `NorthStar.Assets.characterPrefab`. A legacy native
  `northstar.animation.default` component remains supported as a
  compatibility cache for prefabs loaded without an SDK profile;
  it is no longer the final authority when a profile is present.
- `api/assets/assets.js`: `Assets.weaponAnimations("pistol")`
  returns an immutable mapping of idle/fire/reload/empty roles,
  resolved from `animations/weapon/pistol/animations.xml`.
  The current weapon controller still accepts one YCD dictionary per
  weapon; the facade validates this constraint.
- `tools/dev/compose_northstar_bootstrap.py`: generates the public
  protected SDK entry point from module sources; never edit
  `api/northstar/bootstrap.js` independently.

The old `characters/<id>/<id>.character.json` files remain **generated
editor-compatibility projections**, synchronized from XML by
`tools/qa/sync_character_manifests.py --write`. They are not an
independently authored gameplay configuration.

## Project migration

| Project | Character configuration | State |
| --- | --- | --- |
| AbbyPistolDemo | `prefabs/characters/abby.nprefab` | Shared XML + shared pistol catalog |
| NorthStarFirstPersonPlatform | `prefabs/characters/abby.nprefab` | Shared XML + shared pistol catalog |
| NorthStarWeaponRange | `prefabs/characters/abby.nprefab` | Shared XML + shared pistol catalog |
| KaylaNightCity | No Player character prefab declared by `playerConfig.js` | No forced avatar substitution |
| MovingCitiesPrototype | No Player character prefab declared | No forced avatar substitution |
| VehicleSystemsTest | No Player character prefab declared | No forced avatar substitution |

The former preview-only `ellie_preview.nprefab` is not present in the
current active prefab directory. A draft preview XML from this
migration is preserved under
`out/qa/characters/ellie_preview_manifest_unlinked.xml`,
**not** shipped as a phantom runtime prefab.

## Editor

`AssetCatalog::kind_from_extension` recognizes namespaced
`character.xml` as Character and `animations.xml` as Animation.
The Qt Content Browser shows the XML prefab reference, model, rig
and animation-library path. Legacy JSON descriptors remain readable.

## Verification and remaining limits

```powershell
python tools/qa/sync_character_manifests.py
python tools/dev/compose_northstar_bootstrap.py --root engine/northstarcpp/resources/sharedAssets/api --verify
node tests/character_manifest_sdk_smoke.cjs
node tests/character_prefab_animation_smoke.cjs
node tests/weapon_character_reload_js_smoke.cjs
ctest --test-dir out/build -R "^northstarcpp_asset_catalog$" --output-on-failure
```

The Python audit checks XML ID/path ownership, VFS references,
include graph and animation states, prefabs' native model binding,
legacy editor projections and all six projects. Individual tests
exercise resource mapping, controller overrides, malformed profile
rejection, direct prefab instantiation and weapon reload transitions.

This is a **source/manifest functional integration**, not proof of
finished playable Ellie/Isaac rigs, original ICE retargeting, production
Qt Editor GUI inspection, or complete game-level regression on every
project. No shared binary YDD/YMT/YTD/YCD resources were edited by this
migration; unrelated experimental source indexes were preserved.
No commit, push or production `dist` replacement.

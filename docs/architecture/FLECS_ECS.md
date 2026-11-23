# NorthStarCpp — ECS Provider and Scene Ownership

Updated: 2026-11-20. This is the current provider-neutral ECS contract. The 2026-11-13 Win32/Bullet editor-migration snapshot is **not** the current editor workflow.

## Public ABI and implementation

| Responsibility | Current source |
| --- | --- |
| Provider-neutral C ABI | `engine/northstarcpp/modules/api/include/northstarcpp/ecs_api.h` |
| C++ facade | `engine/northstarcpp/modules/api/include/northstarcpp/ecs.hpp` |
| Runtime adapter | `engine/northstarcpp/modules/host/ecs_world.cpp` |
| Flecs provider implementation | `engine/northstarcpp/modules/ecs/flecs/flecs.cpp` |
| Independent provider regression | `tests/ecs_mock_provider.cpp` |

The checked-in `ecs_api.h` defines `NORTHSTARCPP_ECS_API_VERSION = 2`. Entity handles are exposed as `NsEntity` (64-bit); `NsEcsApi` provides entity lifecycle, component set/get/has/remove, queries and world-step operations. Engine consumers must use the adapter and versioned ABI rather than including Flecs internals in gameplay/editor code.

`sdk/include/northstarcpp/` is an **installed/generated SDK output**, not the authored header tree. Source changes belong in `engine/northstarcpp/modules/api/include/northstarcpp/`.

## Scene vs ECS

The active editor is the Qt Editor. Its scene document supports **Scene V3** with stable document IDs, hierarchy, layers, streaming cells, volumes/portals and versioned component data, while legacy versions remain parsable. An authored scene/entity stable ID is **not** interchangeable with a transient provider entity handle. The Scene DTO and the ECS runtime are related through the maintained adapter; neither is permission to bypass the other or to introduce duplicate entity ownership.

For the scene document, selective NEF8 reads and streaming lifecycle see [Scene V3](../world/SCENE_V3_STREAMING.md) and [Binary Scene Formats](../world/BINARY_SCENES.md). For the controller/Pawn/physics composition see [Gameplay Production Gates](../gameplay/GAMEPLAY_FRAMEWORK_PRODUCTION_GATES_2026-11-18.md). Jolt is the default physics integration, with provider substitution governed separately by [Modules](MODULES.md).

## Extensibility and verification

`engine.ecs` is selected through the standard module/provider loader. Its exported tables are version-checked, and a provider switch must not leak Flecs types across the ABI. Optional/legacy implementations must not be described as active simply because their source directories exist.

To validate the ECS slice of **the currently built tree**:

```powershell
.\northstarcpp.cmd build
ctest --test-dir out/build -R "northstarcpp_(flecs_ecs|ecs_provider_independent|editor_ecs_provider_independent)" --output-on-failure
```

These commands are a reproducible **test request**, not a claim that they passed today. The exact current implementation state, evidence and missing acceptance gates are owned by [Capability Registry](../CAPABILITIES.md) and [Current Status](../CURRENT_STATUS.md).

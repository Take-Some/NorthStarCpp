# NorthStarCpp — Unified Engine API / Stage 3

Date: 2026-11-18
Status: **implemented and tested as an incremental source-level bridge**.
The complete Editor script host, external provider loader, and all-engine API
bindings are NOT production-complete.

## 1. Provider Lifecycle

`engine_api_registry.hpp` now maintains a synchronized stack of native
publications per service name. A publication has a provider identity,
context, interface RTTI, major/minor API version, generation and a shared
ownership token. `publishOwned` returns a move-only `Lease`.

- Explicit override promotes a new provider over the current one.
- Resetting the overriding lease restores the previous live publication.
- A shadowed builtin may republish itself without displacing an active plugin;
  stale builtin leases cannot revoke the refreshed snapshot.
- Incompatible major version, RTTI type or editor/runtime context is rejected.
- `resolve` returns a shared pointer retaining the service independently of
  registry replacement or teardown.
- `publishOwned(..., module_residency)` optionally holds a native loader
  residency token, released only after the service and outstanding aliases.
  The module loader MUST acquire and retain a real pin (e.g. HMODULE owner)
  before publishing C++ interfaces. Merely passing an arbitrary object
  does not make a DLL unload-safe.
- `Lease::reset` and manual `unpublish` retire services after unlocking:
  plugin callbacks/destructors may safely call back into the registry.

**Limits:** there is no external C ABI adapter yet, no validated dependency
graph across native providers, no automatic registry integration in the DLL/SO
module-loader lifecycle, and no guarantee that a misbehaving external plugin
will not unload itself without a residency token. Service stacks govern
in-process C++ host metadata and do not isolate native code.

## 2. ScriptRuntime / V8 integration

`engine_api_script_bridge.hpp` binds generated contracts to the existing
`ScriptRuntime::bind(capability, method, callback)` mechanism. Its callbacks
resolve services dynamically on invocation, rather than capturing provider
vtable pointers. They capture the host registry weakly and reject calls after
host destruction.

- Runtime discovery: `engine.registry.listServices()` returns JSON
  descriptors for services registered in the NEW unified registry.
- The Player binds this discovery method in
  `window_script_bindings_host.cpp`. It publishes a real
  `engine.registry` service into a Player-scoped registry owned by
  `AppRuntimeState`.
- Runtime scripts do **not** receive editor-only callbacks.
- A trusted editor host can separately install a scoped bridge with explicit
  `ApiContext::editor` and `allow_editor_reads=true`. Its read-only contract
  currently includes:
  - `engine.editor.assets.project.count()`
  - `engine.editor.assets.shared.count()`
  - `engine.editor.reflection.components.listSchemas()`
- The bridge never returns raw C++ pointers, vtables or plugin callbacks.
  Responses are bounded (1 MiB, 4096 items, max 256 component fields).
  Editor discovery is filtered by the effective host grant, not just a
  caller-supplied context enum.

**Reserved JS name:** the existing V8 engine bootstrap implements
`engine.api("engine.scene")` as a function. Therefore discovery uses
`engine.registry` instead of `engine.api`, preserving the old capability
resolver unchanged.

**Limits:** the Qt Editor does not yet instantiate a dedicated trusted V8
script host with this bridge; read-only editor adapters have been tested with
a mock ScriptRuntime registrar. No automatic generated bindings for all
ECS/Physics/Graphics/etc methods, no arbitrary script mutation, and no
script-level permission policy/transaction dispatcher are implemented.
`listServices()` enumerates services published into the unified registry,
**not** all legacy `runtime.bind` callbacks or all engine systems.

## 3. Single-source script contract generation

- Input: `schemas/engine_api_script_contracts.json`
- Generator: `tools/dev/generate_engine_api_script_contracts.py`
- Output: `engine/northstarcpp/modules/api/include/northstarcpp/engine_api_script_contracts_generated.hpp`
- Output: `sdk/types/northstar-engine-api.generated.d.ts`
- Verify: `python tools/dev/generate_engine_api_script_contracts.py --check`

This is the initial 4-method read-only contract inventory. It is NOT a
reflection-driven auto-binding system for every public C++ method yet.

## 4. Tests and build verification

Standalone `tests/engine_api_registry` CMake/Ninja GCC 16.2 / C++17:
- `engine_api_registry_smoke`: stack fallback, shadowed builtin refresh,
  lease staleness, version/context/type rejection, concurrent readers,
  module residency retention, callbacks re-entering after retirement.
- `engine_api_script_bridge_smoke`: public/runtime discovery, editor deny,
  read-only trusted operations, schema serialization, callback after host
  teardown, dynamic provider override/fallback and argument bounds.
- `engine_api_script_contracts_generated`: generated files match schema.

`CTest`: **3/3 passed** after regeneration.

The configured project compiled the changed Player
`window_script_bindings_host.cpp` and linked `northstarcpp_player.exe`.
The existing `northstarcpp_scripting_smoke` executable was compiled and
`northstarcpp_scripting_abi` passed. A V8-native regression scenario was
added to `tests/scripting_smoke.cpp`, but the active CTest configuration
does not have a dedicated `northstarcpp_scripting_v8` test, so that
scenario is **not yet validated on a real V8 provider**. Do not claim
a real end-to-end V8 execution test passed.

A build also packed the engine's shared asset archive successfully. Neither
the external player distribution nor any committed release was replaced.

## 5. Next architectural steps

P0: Hook actual external DLL/SO loader into module residency ownership and
define a stable C ABI / unload grace period. Add sidecar crash/exception and
true hot-reload tests against external providers.

P0: Create a trusted Qt Editor ScriptRuntime scope with capability grants,
method dispatch on the appropriate thread and lifecycle tracking. Exercise
editor V8 calls end-to-end without exposing edit permissions to Player.

P1: Make the API schema generator consume annotated C++ reflection metadata
instead of maintaining a separate hand-authored method inventory, and
generate both TypeScript and V8 dispatch adapters from that schema.

P1: Add command-based Editor mutation services with validation,
transactional Undo/Redo, and property editing for enums, vectors, materials
and vehicles; measure UI p95/p99 and hot reload safety.

No Git commit/push was performed. Existing unrelated changes are retained.

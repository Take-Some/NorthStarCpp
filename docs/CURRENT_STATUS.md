# NorthStarCpp — Current Engineering Status

Updated: 2026-11-20. Scope: the **current working tree** of NorthStarCpp
(CMake source version **0.7.2**); this is **not** a released/clean-machine
verified package. This file owns release risks and the most recent
acceptance verdict, not a second list of implementation claims.

## What the engine can do today

**Single authoritative answer:**
[Capability Registry](CAPABILITIES.md) generated from
[architecture/capability_registry.json](../architecture/capability_registry.json).

The registry distinguishes `implemented`, `partial`, `experimental`,
`blocked`, and `planned`; every entry lists its code, test source,
responsible specification and limitation. A test's **existence** and a
dated targeted **PASS** are different evidence classes. The actual module
owners and provider targets come from the separate
[architecture module catalog](../architecture/module_catalog.json), not
from a hand-edited table in this or another Markdown file.

## Latest observed acceptance (dated, scoped)

The **2026-11-20 GPU Asset Residency P0** report records focused runtime, asset, renderer and Player verification under `out/build`. The manager introduces async AssetStore requests and fence-aware resource lifetime, and D3D12/Vulkan texture-upload paths were improved. It is **not** yet a universal production GPU manager for textures, meshes and all animation resources. See [GPU Asset Residency P0](assets/GPU_ASSET_RESIDENCY_P0_2026-11-20.md). These results come from the dated report; this documentation change did not run a new renderer benchmark or complete release suite.

The **2026-11-19 TimeCycle / Weather / Audio slice** compiled Player and
Qt Editor and reported seven passing native/Qt focused smoke tests. It
included VFS-loading the actual KaylaNightCity Highway 101 profile, a
600-step camera/observer traversal, GPU-image capture, and a native
PCM test of underwater filtering. A simulated observer crossing is
**not** a controlled Jolt pawn gameplay walkthrough. The exact
measurements, implementation paths and limitations are in
[TimeCycle Milestone Implementation and QA](environment/TIMECYCLE_MILESTONE_IMPLEMENTATION_QA_2026-11-19.md).

The previous **2026-11-18 isolated `out/q7`** gameplay/navigation/camera/
asset/Qt verification and its exact tested cases remain documented in
[Gameplay Production Gates](gameplay/GAMEPLAY_FRAMEWORK_PRODUCTION_GATES_2026-11-18.md).
That evidence is not a full-regression result for a later dirty checkout.
Historical failed tests from the earlier `out/build` snapshot remain in
[1.0 Execution Plan](release/NORTHSTARCPP_1_0_EXECUTION_PLAN_2026-11-18.md).

## Unclosed production gates

- **D3D12 long-run crash:** a recent KaylaNightCity 1,000-frame replay
  terminated with `0xC0000005`. The observed stack involved script
  input/JSON decoding; the memory corruption root cause is not established.
- **Vulkan/D3D12 image parity:** the double-brightness G-buffer defect was
  corrected, but measured luminance and cloud pixel differences persist;
  HDR/SDR reference color management remains unaccepted.
- **End-to-end game:** manual Qt Viewport/PIE authoring checks, genuine
  vehicle passenger and Jolt-controlled weather traversals, live audio
  capture, and large-population AI/navigation have not all passed.
- **Release/SDK:** full clean build, complete CTest matrix, package
  verification, independent Windows install, licensing review and ABI
  substitution matrix have not been signed off.

These are **release gates**, not proof that the underlying systems are
absent. A focused smoke PASS cannot close any of these gates by itself.

## Documentation and verification workflow

Use [Quick Start](START_HERE.md) to build, [Module Loading](architecture/MODULES.md)
for ABI precedence, [Capability Registry](CAPABILITIES.md) to ask whether a
feature exists, and [Documentation Index](INDEX.md) for dated detailed
reports. To detect drift after code changes:

```powershell
python tools/docs_audit.py --write-index
python tools/docs_audit.py --check
python tools/capability_registry.py --check
```

No documentation inventory can automatically certify runtime stability.
When an API changes, update its registry entry, primary specification and
a reproducible test before declaring the new behavior supported.

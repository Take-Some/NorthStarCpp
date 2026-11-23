<p align="center">
  <img src=".github/NorthStar.png" alt="NorthStar — gold compass star logo" width="100%" />
</p>

<h1 align="center">NorthStarCpp</h1>

<p align="center"><strong>A modular C++ game engine, built to evolve.</strong></p>

<p align="center">Native tools · Replaceable engine capabilities · Extensible runtime · Open-world foundations</p>

<p align="center">
  <a href="https://isocpp.org/"><img alt="C++17" src="https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&amp;logo=cplusplus&amp;logoColor=white" /></a>
  <a href="https://cmake.org/"><img alt="CMake and Ninja" src="https://img.shields.io/badge/Build-CMake%20%2B%20Ninja-064F8C?style=flat-square&amp;logo=cmake&amp;logoColor=white" /></a>
  <a href="https://gcc.gnu.org/"><img alt="GNU GCC" src="https://img.shields.io/badge/Toolchain-GNU%20GCC-4B6C21?style=flat-square&amp;logo=gnu&amp;logoColor=white" /></a>
  <a href="https://www.qt.io/"><img alt="Qt 6" src="https://img.shields.io/badge/Editor-Qt%206-41CD52?style=flat-square&amp;logo=qt&amp;logoColor=white" /></a>
  <a href="CMakeLists.txt"><img alt="Version 0.7.2" src="https://img.shields.io/badge/Version-0.7.2-DFAC35?style=flat-square" /></a>
  <a href="docs/CURRENT_STATUS.md"><img alt="Active development" src="https://img.shields.io/badge/Status-Active%20Development-F59E0B?style=flat-square" /></a>
</p>

<p align="center">
  <a href="#getting-started">Getting started</a> ·
  <a href="#engine-systems">Engine systems</a> ·
  <a href="#architecture">Architecture</a> ·
  <a href="#documentation">Documentation</a> ·
  <a href="https://github.com/Take-Some/NorthStarCpp">Repository</a>
</p>

---

## Overview

**NorthStarCpp** is a native **C++17 game engine and development toolkit** focused on clear subsystem boundaries, an extensible capability ABI, and useful tools for building interactive 3D projects.

Instead of binding the runtime to a single backend, NorthStarCpp resolves capabilities by stable `engine.*` interfaces. Implementations can be linked into the engine as **builtin providers** or delivered as replaceable **external DLL/SO plugins**. The editor, player, SDK, asset pipeline, and test tools share this architecture.

> **Development status:** NorthStarCpp is an actively developed engine, **not a production-certified Unreal Engine alternative**. Individual subsystems and targeted regression tests work; complete release acceptance, advanced rendering, and large-world workflows are still evolving. See the [current engineering status](docs/CURRENT_STATUS.md).

## Highlights

<table>
<tr>
<td width="50%" valign="top">
<h3>Modular by design</h3>
<p>Versioned native capability interfaces, provider selection, and ABI validation. External plugins can override compatible builtin capabilities without changing game-facing APIs.</p>
</td>
<td width="50%" valign="top">
<h3>Native development tools</h3>
<p>A <strong>Qt 6 Project Manager</strong>, a <strong>Qt Editor</strong>, and a dedicated <strong>Asset Browser</strong> for scenes, projects, resources, and authoring workflows.</p>
</td>
</tr>
<tr>
<td valign="top">
<h3>Assets and streaming</h3>
<p>Virtual file system, shared/project assets, asynchronous resource requests, cache management, and NEF8-based scene and resource workflows.</p>
</td>
<td valign="top">
<h3>World foundations</h3>
<p>Versioned binary scenes, prefabs, spatial streaming support, ECS integration, and world-partition-oriented tooling under active development.</p>
</td>
</tr>
<tr>
<td valign="top">
<h3>Game runtime</h3>
<p>Physics, input, audio, scripting integration, save-game support, and a standalone native player.</p>
</td>
<td valign="top">
<h3>Engineering workflow</h3>
<p>GCC/MinGW-w64, CMake, Ninja, CTest, reproducible tooling, module manifests, and release/package validation.</p>
</td>
</tr>
</table>

## Getting started

### Requirements

The primary Windows development environment uses:

- **Windows x64** with **GNU GCC / MinGW-w64** (MSYS2 is supported).
- **CMake 3.21+** and **Ninja**.
- **Qt 6 Widgets** built for the **same MinGW toolchain** as the engine.
- **Python** for development commands, checks, and packaging tools; the project manager itself is native C++/Qt.
- **Git** with submodule support.

Selected features require additional third-party libraries or SDKs. In particular, native V8 scripting requires a compatible, separately configured **V8 SDK**.

### Clone

~~~powershell
git clone --recurse-submodules https://github.com/Take-Some/NorthStarCpp.git
cd NorthStarCpp
~~~

If the repository has already been cloned:

~~~powershell
git submodule update --init --recursive
~~~

### Build and run

Launch the native project browser using `northstarcpp.cmd` without arguments, or use the CLI:

~~~powershell
.\northstarcpp.cmd doctor
.\northstarcpp.cmd configure
.\northstarcpp.cmd build
.\northstarcpp.cmd test
.\northstarcpp.cmd editor
.\northstarcpp.cmd run --target player
~~~

The editor and player require a successfully configured build and their relevant runtime modules. For toolchain setup and launch details, follow the [quick start](docs/START_HERE.md) and [GNU GCC guide](docs/release/GCC_DEVELOPMENT_SHELL.md).

## Engine systems

The engine contains native C++ systems for scene/NEF8 assets, ECS, Jolt
physics, renderer providers (D3D11, D3D12, Vulkan), Qt authoring, scripting,
vehicles, animation, UI, audio and VFX. **Their implementation and verification
levels differ.** The [generated Capability Registry](docs/CAPABILITIES.md)
is the only maintained matrix of current functionality, evidence and
limitations; the machine-readable
[architecture/capability_registry.json](architecture/capability_registry.json)
owns the per-feature status. Provider IDs and targets are derived from
[architecture/module_catalog.json](architecture/module_catalog.json).
Do not infer full API parity from the presence of a module.

## Development applications

| Tool | Purpose |
| :--- | :--- |
| **Project Manager** | Discover, create, inspect, import, and launch projects |
| **Qt Editor** | Scene hierarchy, object editing, viewport, and authoring workflows |
| **Asset Browser** | Browse models, textures, materials, and virtual dictionary resources |
| **Player** | Launch and validate project scenes in the native runtime |
| **Shader Generator** | Shader-related development utilities |

The active editor is the **Qt-based editor**. Its GPU viewport, docked Content Browser, World Outliner, Details and Play-In-Editor are implemented at different acceptance levels. Complete component authoring, multi-editor transactions, advanced world tools and cross-provider visual parity are **not** yet release-certified; consult the capability registry and current QA gates.

See [Qt Project Browser](docs/editor/PROJECT_BROWSER_QT.md), [Content Browser](docs/editor/QT_CONTENT_BROWSER.md), and [Editor progress](docs/rendering/EDITOR_GPU_VIEWPORT_ECS_COMPONENTS_2026-11-14.md).

## Architecture

NorthStarCpp keeps **public contracts**, **engine implementations**, **third-party dependencies**, and **build outputs** distinct.

~~~text
NorthStarCpp/
├── architecture/              Module and capability registries
├── sdk/vendor/                Third-party dependencies and licenses
├── engine/northstarcpp/
│   ├── modules/api/include/northstarcpp/  Maintained public ABI headers
│   ├── modules/              Runtime and provider implementations
│   └── resources/sharedAssets/           Engine-owned shared assets
├── ../Projects/               Game/sample project workspaces (sibling directory)
├── tools/                     Development, QA and packaging utilities
├── tests/                     Unit/integration regression tests
├── docs/                      Generated capability index and specifications
├── config/                    Configuration templates
└── out/, dist/                Generated build/package outputs (if present)
~~~


### One API, multiple providers

~~~text
Editor / Player / Project
           │
           ▼
     engine.* API
           │
           ▼
     Capability loader
       ┌───┴────┐
       ▼        ▼
    Builtin   External
    provider  DLL / SO
~~~

A compatible external provider can take precedence over a builtin implementation through the documented discovery and override rules. Not every planned `engine.*` capability has completed provider-substitution testing yet.

Read [Repository Architecture](docs/architecture/ARCHITECTURE.md), [Engine Layout](docs/architecture/ENGINE_LAYOUT.md), and [Module Loading](docs/architecture/MODULES.md) for the authoritative design.

## Testing and distribution

Run the test suite after configuring and building:

~~~powershell
.\northstarcpp.cmd test
~~~

A clean release build and packaging workflow is available through:

~~~powershell
.\tools\build_release.cmd
~~~

Release packaging includes module and dependency checks, but **a successful local build is not proof of certified production readiness**. Consult the [distribution guide](docs/release/DISTRIBUTION.md) and [current status](docs/CURRENT_STATUS.md) and [release execution plan](docs/release/NORTHSTARCPP_1_0_EXECUTION_PLAN_2026-11-18.md) before shipping.

## Documentation

| Guide | Topics |
| :--- | :--- |
| [Capability Registry](docs/CAPABILITIES.md) | Current feature/status matrix, source files, tests, limitations and providers |
| [Documentation Index](docs/INDEX.md) | All maintained references and historical reports |
| [Current Status](docs/CURRENT_STATUS.md) | Latest documented engineering results and open production gates |
| [Documentation Policy](docs/DOC_POLICY.md) | One owner per fact, evidence, formatting and historical QA rules |
| [Quick Start](docs/START_HERE.md) | First launch, commands, and project setup |
| [Architecture](docs/architecture/ARCHITECTURE.md) | Repository boundaries and dependency direction |
| [Modules & Plugins](docs/architecture/MODULES.md) | ABI contracts, builtin providers, and runtime overrides |
| [Qt Project Browser](docs/editor/PROJECT_BROWSER_QT.md) | Project discovery, Qt, and launch workflow |
| [Qt Content Browser](docs/editor/QT_CONTENT_BROWSER.md) | Asset browsing and preview |
| [Scenes & Streaming](docs/world/SCENE_V3_STREAMING.md) | Scene format and streaming model |
| [Prefabs](docs/gameplay/PREFABS.md) | Prefab creation and instantiation |
| [Scripting](docs/scripting/SCRIPTING_API.md) | JavaScript/V8 contracts and scripting API |
| [Distribution](docs/release/DISTRIBUTION.md) | Release builder and packaging checks |
| [Historical Readiness Audit (Nov 14)](docs/release/FULL_ENGINE_READINESS_AUDIT_2026-11-14.md) | Prior point-in-time snapshot; see Current Status above |

## Contributing and legal notes

NorthStarCpp is under active architectural development. Before making changes, review the [architecture contracts](docs/architecture/ARCHITECTURE.md), keep module ownership explicit, preserve public ABI compatibility when required, and add relevant tests.

The repository contains adapted historical sources and third-party dependencies. **Preserve original copyright notices, attribution, and applicable third-party licenses.** Public availability of a source tree does not by itself grant rights to redistribute separately licensed dependencies or external game assets.

Project root license: [GNU GPL v3](LICENSE). See [Authorship & Licenses](docs/release/AUTHORSHIP.md) for additional information.

---

<p align="center"><strong>NorthStarCpp</strong> · Engine &amp; tools by <strong>Kayla's Systems</strong></p>

<p align="center"><em>Developed and maintained by Kayla Verner · 2026</em></p>

<p align="center"><a href="#northstarcpp">Back to top</a></p>

# NorthStarCpp — Unreal Engine 5.3.2 Tooling Gap Analysis

Date: 2026-11-18. Scope: analysis and recommendations only; no Unreal engine source copied.

## Inspected reference

- GitHub mirror: https://github.com/Mccrae123/Unreal-Engine-5.3.2
- Branch: release, commit 3aebb45780906b05ef46e94ebc0329ceef0dfd22 (2023-12-20).
- Engine/Build/Build.version: MajorVersion 5, MinorVersion 3, PatchVersion 2.
- Inspected directory listings: Engine/Source/Programs (72 program directories),
  Engine/Build (24 entries), Engine/Build/Graph, Engine/Build/Graph/Examples,
  Engine/Source/Programs/AutomationTool, UnrealBuildTool, AutomationTool/Gauntlet,
  AutomationTool/Scripts, UnrealBuildTool/Executors and Matchers.
- Cross-referenced Epic public docs for UBT, AutomationTool, BuildGraph, Gauntlet,
  DDC, shader compilation and Unreal Insights.

## NorthStarCpp baseline

The local tools/ tree contains 349 repository-owned files excluding
node_modules and Python __pycache__. Of these, 188 have a .py extension;
the total also contains templates, authored assets, code, scripts and backups.
Do not equate this count to 349 runnable command-line tools.

Existing capabilities (preserve and extend rather than replace):

| Purpose | Current NorthStar ownership |
| --- | --- |
| Unified entry point | tools/dev/cli.py (doctor, configure, build, test, editor, dist, projects) |
| Build/release staging | tools/build_dist.py, build_game.py, build_dev_split.py, deploy_qt.py, split_distribution.py |
| QA | tools/qa_runner.py (CTest, JUnit and HTML), release_readiness_gate.py, release_milestone_gate.py |
| Asset identity and DDC | tools/asset_pipeline.py (stable IDs, dependency keys and DDC metadata) |
| Archive | tools/pack_nsp.py (deterministic NSP packing and verification) |
| Shader tooling | tools/shader_generator, generate_vulkan_material_spirv.py and related scripts |
| Diagnostics | tools/dev/inspect_native_minidump.py, tools/dev/capture_fps_qa.py, tools/qa/compare_sky_gpu_captures.py |
| Source/catalog integrity | tools/verify_architecture.py, tools/docs_audit.py, CMake/CTest |
| Asset import and conversions | native_* loaders, YMAT/YCD/NEF8, NAC packers and project-specific tools |

Some developer scripts are one-time structural migrations, dated conversion
scripts or retained backups inside tools/dev. Treat these as provenance and
audit their call sites before archival; do not delete or rename blindly.

## Comparison

| UE 5.3.2 tool | NorthStar counterpart | Transferable improvement |
| --- | --- | --- |
| UnrealBuildTool plus executors | CMake/Ninja plus tools/dev/cli.py | Structured build diagnostics, dependency/cost summaries, per-job cache decisions. Keep CMake. |
| AutomationTool + BuildGraph | build_dist.py, build_game.py, qa_runner.py | Declarative task DAG with deterministic inputs/outputs, incremental execution, retries, resource budgets and resumable artifacts. |
| Gauntlet and Automation Tests | CTest and qa_runner.py | Scenario-driven real Player/Editor sessions, multi-process testing, strict startup/exit and frame/image acceptance. |
| ShaderCompileWorker | shader_generator and SPIR-V scripts | Asynchronous backend-neutral shader jobs, cross-backend permutations, compile diagnostics and shared cache. |
| DerivedDataBuildWorker/DerivedDataTool | asset_pipeline.py | Actual cooked DDC blobs (textures, audio, shaders, collision and derived prefabs); integrity/locking/eviction and dependency invalidation. |
| UnrealPak/BuildPatchTool/Virtualization | pack_nsp.py and registry | Differential content manifest, content-addressed chunking, integrity checks, patch-friendly NSP layouts. |
| Unreal Insights, UnrealTraceServer, CSVTools | minidump, frame capture and QA tools | Per-frame structured CPU/GPU/physics/animation/streaming traces, counters, p95/p99 and regression reports. |
| IncludeTool / UBT matchers | verify_architecture.py and compiler logs | Include dependency inspection, GCC/Clang diagnostic normalization, duplicate header/dependency warnings. |
| ImageValidator / TextureBuildWorker | image and native texture converters | Visual golden-image tolerance, texture format validation, parallel texture build jobs. |

The UE project includes additional specialized programs (CrashReportClient,
UnrealFrontend, UnrealHitchParser, Unsync, UnrealVirtualizationTool), but
building identical products is not necessary for current NorthStar goals.

## Recommended P0 — one native tool platform

1. Retain tools/dev/cli.py as the public command dispatcher. Introduce a
   tools/tool_registry.py registry with capability, version, inputs, outputs,
   dependency list, optional destructive effects, working directory, timeout,
   toolchain requirements and QA evidence contract for each tool.
2. Add tools/task_graph.py (or a small C++ command-line equivalent) using a
   DAG of existing CMake/pack/QA actions. Core nodes:
   Validate -> Configure -> Build -> Cook -> Pack -> Smoke -> PackageQA.
   Signed production publishing remains a separately approved step.
3. Standard CLI flags across new/maintained tools: --help, --dry-run,
   --json, --output, --fail-fast, and --explain where applicable.
   Strict exit codes and atomic outputs; no implicit source rewriting.
4. Centralize common subprocess, path containment, atomic JSON, hash, and
   diagnostic-report helpers currently repeated in top-level scripts.
   Same helper names in multiple files are NOT proof of byte-for-byte
   duplication: migrate based on tests and semantic equivalence.

Acceptance: re-running the graph with unchanged inputs does not recook
unaffected assets; changing a shader invalidates only its dependency closure;
a failed task leaves the last verified package intact.

## Recommended P1 — worker processes and content cache

- Shader Worker: C++ process with a versioned request/response ABI for
  D3D12 DXIL and Vulkan SPIR-V, shader reflection, Material Graph permutations,
  PSO descriptors, cancellation, bounded concurrency and a shared DDC key.
- Asset Cook Worker: NEF8 member-aware import graph (YDD/YTD/YCD/YMT/YMAT,
  XML prefabs and scenes), hashes of binary dependencies, real cooked payloads
  and named member IDs rather than only quoted textual dependency edges.
- DDC service: atomic records, file locking, corruption detection, optional
  shared/remote read-through cache, eviction policy and reproducibility tests.
- QA Sessions (Gauntlet-style): run real KaylaNightCity/AbbyPistolDemo sessions,
  enforce lifecycle and logs, capture referenced image baselines and compare
  CPU/GPU counters across graphics providers and physics provider configurations.

Acceptance: no raw source overwrite, no false cache hits, deterministically
reproducible cook keys, and actual project-scene GPU evidence.

## Recommended P1/P2 — profiler and operator tools

- NorthStar Trace: timestamped events with stable correlation IDs for
  ECS -> Physics -> Animation -> Render Graph -> GPU, fixed-step timeline,
  task queue delays, asset streaming and memory usage.
- Small Qt Tools Dashboard over existing JSON/JUnit/manifest outputs: show
  running tasks, build graph progress, failing assertions, source/provenance,
  screenshots and precise resource timings.
- Incremental NSP patcher and patch validation after the stable asset-ID and
  content-addressed-cook layers are established.
- CI/SDK quality: compiler diagnostics normalizer, include/dependency
  checks, manifests for generated files, case-sensitive path audits.

## Not recommended to copy

- A second build system in place of CMake/Ninja, the full C# UBT stack,
  UObject-specific UnrealHeaderTool or Unreal's proprietary reflection model.
- Horde/Perforce/cloud build infrastructure before local deterministic
  jobs, tests and cache validity are reliable.
- Unreal source code or binaries in the GPL-licensed NorthStarCpp tree.
  Epic's EULA restricts combining UE engine code with GPL code; implement
  the engineering ideas independently from specifications.

## Suggested implementation split

tools/
  core/                 CLI registry, task graph, path/hash/report helpers
  build/                wrappers for CMake, packaging, SDK and releases
  cook/                 asset registry, worker and binary DDC integration
  shader/               compile worker, shader reflection and PSO cache
  qa/                   CTest scenarios, game sessions, GPU baselines
  diagnostics/          traces, crash dumps, perf summaries and log matching
  projects/             project-specific conversions, examples and migrations
  legacy/               referenced one-time scripts and historic snapshots

This is a proposed layout, not a request to move existing files without
checking imports, project tool paths and CMake commands.

## Relevant references

- https://dev.epicgames.com/documentation/en-us/unreal-engine/how-to-use-buildgraph-for-unreal-engine
- https://dev.epicgames.com/documentation/en-us/unreal-engine/gauntlet-automation-framework-in-unreal-engine
- https://dev.epicgames.com/documentation/unreal-engine/using-derived-data-cache-in-unreal-engine
- https://dev.epicgames.com/documentation/unreal-engine/unreal-insights-in-unreal-engine
- https://www.unrealengine.com/ue-on-github/

## Current verified NorthStar 0.7.1 release context

Separate from this comparison: 0.7.1 QA Player, Qt Editor and modules were built
in out/q7; five selected CTest cases passed; KaylaNightCity Player
runtime-init-smoke reached READY with 0 warnings/failures; isolated Engine and
GameClient development ZIP archives were produced under out/package/development.
These are not approved production releases.

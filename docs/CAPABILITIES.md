# NorthStarCpp — Capability Registry

> GENERATED: `python tools/capability_registry.py --write`.
> Do not manually maintain this page; edit
> [capability_registry.json](../architecture/capability_registry.json)
> to change a capability statement, and
> [module_catalog.json](../architecture/module_catalog.json)
> to change module ownership.

Source snapshot: **2026-11-23**. Source version from CMake:
**0.8.0**. The working tree can contain uncommitted changes;
a source file or CTest definition is **not** a passing current-build test.
This document is a *feature inventory*, not an engine 1.0 release certification.

## Coverage overview

| Status | Entries | Meaning |
| --- | ---: | --- |
| `implemented` | 7 | Functionality exists for the stated scope; no claim of full-system/release QA. |
| `partial` | 34 | Usable subset implemented, material integration or production acceptance still missing. |
| `experimental` | 1 | Optional/legacy path, not default or not fully integrated. |
| `blocked` | 1 | A known release/testing gate prevents declaring the scope ready. |
| `planned` | 0 | No verified implementation in the referenced runtime. |

### Evidence levels

Feature statuses describe the scope of implementation, while validation
describes **what is actually substantiated**. Every claim links to its
source, test declaration and one detailed document; test declaration
alone never implies a PASS.

| Evidence | Interpretation |
| --- | --- |
| `source_only` | Source exists; no current targeted test result asserted. |
| `source+test_defined` | Implementation and named test source exist; no current PASS implied. |
| `targeted_pass_2026-11-19` | A specifically scoped local test PASS was reported on 2026-11-19; not full regression. |
| `observed_failure_2026-11-19` | Known crash in the 2026-11-19 GPU/runtime QA report; source remains present. |
| `source+known_open_gates` | Implementation/tool exists but stated release gates are open. |

## Feature inventory

In the implementation column, directories are valid source owners.
QA scopes are explicitly qualified; known limitations are not silently
upgraded into unsupported claims.

### Foundation (14)

| ID / capability | State | Evidence | Owner and source | Tests | Limit |
| --- | --- | --- | --- | --- | --- |
| `foundation.api_registry` — EngineApiRegistry and reflection/bindings | `partial` | `source+test_defined` | [Specification / QA](scripting/ENGINE_API_EDITOR_MIGRATION_2026-11-18.md); [engine_api_registry.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/engine_api_registry.hpp) | [engine_api_registry_smoke.cpp](../tests/engine_api_registry_smoke.cpp), [engine_api_script_bridge_smoke.cpp](../tests/engine_api_script_bridge_smoke.cpp) | Not every Qt tool and runtime domain has migrated to the registry. |
| `foundation.asset_registry` — Asset dependency registry, DDC and cooking | `partial` | `source+test_defined` | [Specification / QA](assets/ASSET_PIPELINE_P1_FOUNDATION_2026-11-18.md); [asset_streaming.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/asset_streaming.hpp) | [asset_dependency_registry_smoke.cpp](../tests/asset_dependency_registry_smoke.cpp) | Unified editor/provider registry and complete cooked binary dependency closure remain pending. |
| `foundation.assets_vfs` — Shared/project VFS and NSP archive mounting | `partial` | `source+test_defined` | [Specification / QA](assets/VFS_SHARED_ASSETS.md); [assets.cpp](../engine/northstarcpp/modules/host/assets.cpp) | [nsp_vfs_smoke.cpp](../tests/nsp_vfs_smoke.cpp), [nsp_hot_swap_smoke.cpp](../tests/nsp_hot_swap_smoke.cpp) | Open archive handles and hot replacement still need native GUI/Windows verification. |
| `foundation.character_prefab_xml` — Canonical XML character prefabs and shared animation libraries | `partial` | `targeted_pass_2026-11-19` | [Specification / QA](animation/CHARACTER_PREFAB_MANIFEST_MIGRATION_2026-11-19.md); [services.js](../engine/northstarcpp/resources/sharedAssets/api/character/services.js), [Prefab.js](../engine/northstarcpp/resources/sharedAssets/api/scene/Prefab.js), [assets.js](../engine/northstarcpp/resources/sharedAssets/api/assets/assets.js), [asset_catalog.cpp](../engine/northstarcpp/modules/editor/asset_catalog.cpp) | [character_manifest_sdk_smoke.cjs](../tests/character_manifest_sdk_smoke.cjs), [character_prefab_animation_smoke.cjs](../tests/character_prefab_animation_smoke.cjs), [asset_catalog_smoke.cpp](../tests/asset_catalog_smoke.cpp) | Historical XML/profile and catalog QA passed on 2026-11-19; ICE native playback, full rig retarget parity and GUI visual acceptance remain unverified. The Abby XML fixture is absent from the current checkout; the named Abby-based regressions have not been revalidated against current shared characters. |
| `foundation.diagnostics` — Multisink logging and crash diagnostics | `implemented` | `source+test_defined` | [Specification / QA](architecture/LOGGER.md); [multisink](../engine/northstarcpp/modules/logger/multisink) | [logger_smoke.cpp](../tests/logger_smoke.cpp) | Diagnostics coverage is not proof that all access violations are recovered. |
| `foundation.ecs` — Flecs ECS provider | `implemented` | `source+test_defined` | [Specification / QA](architecture/ARCHITECTURE.md); [flecs.cpp](../engine/northstarcpp/modules/ecs/flecs/flecs.cpp) | [ecs_smoke.cpp](../tests/ecs_smoke.cpp) | Full editor/game object parity is not independently certified. |
| `foundation.frame_qos` — FrameQoS normalized profiler counters | `partial` | `targeted_pass_2026-11-19` | [Specification / QA](rendering/FRAME_QOS_STREAM_BUDGET_VISIBILITY_P0_2026-11-19.md); [frame_qos.hpp](../engine/northstarcpp/modules/shared/frame_qos.hpp), [frame_profiler.hpp](../engine/northstarcpp/modules/shared/frame_profiler.hpp) | [frame_qos_visibility_smoke.cpp](../tests/frame_qos_visibility_smoke.cpp) | Counters cover instrumented sources only; no full VRAM/GPU visibility profiling. |
| `foundation.input` — Win32 and XInput input provider | `implemented` | `source+test_defined` | [Specification / QA](architecture/MODULES.md); [win32_xinput.cpp](../engine/northstarcpp/modules/input/win32/win32_xinput.cpp) | [input_smoke.cpp](../tests/input_smoke.cpp) | Windows provider; cross-platform client input not certified. |
| `foundation.module_loader` — Capability ABI and provider selection | `implemented` | `source+test_defined` | [Specification / QA](architecture/MODULES.md); [module_loader.cpp](../engine/northstarcpp/modules/host/module_loader.cpp) | [provider_inspector_smoke.cpp](../tests/provider_inspector_smoke.cpp) | The existence of ABI dispatch does not prove all providers interchangeable. |
| `foundation.prefabs` — Prefab composition and authored actors | `partial` | `source+test_defined` | [Specification / QA](gameplay/PREFABS.md); [editor_prefab_composition.cpp](../engine/northstarcpp/modules/editor/editor_prefab_composition.cpp) | [prefab_composition_smoke.cpp](../tests/prefab_composition_smoke.cpp) | Full editor prefab regression/round-trip and every weapon prefab are not certified. |
| `foundation.scene` — NEF8 binary scenes and Scene V3 | `implemented` | `source+test_defined` | [Specification / QA](world/SCENE_V3_STREAMING.md); [scene_v3.cpp](../engine/northstarcpp/modules/host/scene_v3.cpp) | [scene_binary_smoke.cpp](../tests/scene_binary_smoke.cpp), [scene_chunked_smoke.cpp](../tests/scene_chunked_smoke.cpp) | World streaming and binary scene round-trips require additional project-specific acceptance. |
| `foundation.scripting` — V8 scripts and script-service provider | `partial` | `source+test_defined` | [Specification / QA](scripting/SCRIPTING_API.md); [window_script_bindings.cpp](../engine/northstarcpp/modules/editor/window_script_bindings.cpp) | [scripting_smoke.cpp](../tests/scripting_smoke.cpp), [engine_api_script_bridge_smoke.cpp](../tests/engine_api_script_bridge_smoke.cpp) | Native V8 SDK is optional; script host stability has a live D3D12-frame regression. |
| `foundation.stream_budgeter` — Adaptive streaming prefetch budget | `partial` | `targeted_pass_2026-11-19` | [Specification / QA](rendering/FRAME_QOS_STREAM_BUDGET_VISIBILITY_P0_2026-11-19.md); [stream_budgeter.hpp](../engine/northstarcpp/modules/host/stream_budgeter.hpp), [window_scene_streaming.cpp](../engine/northstarcpp/modules/editor/window_scene_streaming.cpp) | [frame_qos_visibility_smoke.cpp](../tests/frame_qos_visibility_smoke.cpp) | Applies only to window prefetch starts; scene cell/GPU upload budget not unified. |
| `foundation.ymat_xml` — NEF8 XML YMAT material format | `implemented` | `source+test_defined` | [Specification / QA](materials/YMAT_XML_ONLY_MIGRATION_2026-11-18.md); [material_ymat_xml.cpp](../engine/northstarcpp/modules/host/material_ymat_xml.cpp) | [material_resources_smoke.cpp](../tests/material_resources_smoke.cpp) | This XML-only rule applies to YMAT, not every independent asset type. |

### Rendering (10)

| ID / capability | State | Evidence | Owner and source | Tests | Limit |
| --- | --- | --- | --- | --- | --- |
| `render.clouds` — 3D volumetric clouds and temporal sky history | `partial` | `source+test_defined` | [Specification / QA](environment/CLOUD_TEMPORAL_HISTORY_FOG_PARITY_2026-11-18.md); [sky_cloud_temporal.hpp](../engine/northstarcpp/modules/render/shared/sky/sky_cloud_temporal.hpp) | [sky_cloud_temporal_smoke.cpp](../tests/sky_cloud_temporal_smoke.cpp) | D3D12/Vulkan visual cloud parity and per-scene temporal stability not complete. |
| `render.d3d11` — Direct3D 11 provider | `partial` | `source+test_defined` | [Specification / QA](architecture/MODULES.md); [d3d11.cpp](../engine/northstarcpp/modules/render/d3d11/d3d11.cpp) | [render_d3d11_material_smoke.cpp](../tests/render_d3d11_material_smoke.cpp) | Compatibility fallback; modern D3D12/Vulkan effects are not feature-parity verified. |
| `render.d3d12` — Direct3D 12 provider | `partial` | `observed_failure_2026-11-19` | [Specification / QA](environment/TIMECYCLE_MILESTONE_IMPLEMENTATION_QA_2026-11-19.md); [renderer_frame.cpp](../engine/northstarcpp/modules/render/d3d12/renderer_frame.cpp) | [render_d3d12_smoke.cpp](../tests/render_d3d12_smoke.cpp) | 1000-frame KaylaNightCity rerun crashed in script input JSON path; overall runtime QA remains blocked. |
| `render.deferred` — Deferred G-buffer and HDR postprocessing | `partial` | `source+test_defined` | [Specification / QA](rendering/RENDERER_GBUFFER_POSTFX_PARITY_2026-11-16.md); [deferred_resolve.frag](../engine/northstarcpp/builtInShaders/vulkan/deferred/deferred_resolve.frag) | [renderer_gbuffer_parity_gpu.py](../tests/renderer_gbuffer_parity_gpu.py) | Color-managed HDR/SDR parity and full GPU post-FX acceptance still open. |
| `render.material_graph` — Material Graph and asynchronous material authoring | `partial` | `source+test_defined` | [Specification / QA](materials/MATERIAL_EDITOR_VISUAL_WORKSPACE_2026-11-16.md); [material_graph_xml.cpp](../engine/northstarcpp/modules/host/material_graph_xml.cpp) | [material_graph_v3_smoke.cpp](../tests/material_graph_v3_smoke.cpp), [material_precache_smoke.cpp](../tests/material_precache_smoke.cpp) | GPU preview/compilation PSO timing and uniform parity require production validation. |
| `render.render_graph` — Render Graph resources and execution | `partial` | `source+test_defined` | [Specification / QA](rendering/NORTHSTAR_RENDER_GRAPH_RESOURCES_2026-11-15.md); [render_graph.hpp](../engine/northstarcpp/modules/render/shared/graph/render_graph.hpp) | [render_graph_smoke.cpp](../tests/render_graph_smoke.cpp), [render_graph_vulkan_executor_smoke.cpp](../tests/render_graph_vulkan_executor_smoke.cpp) | Alias/barrier and cross-backend graph parity not release verified. |
| `render.sky_weather` — Sky, global TimeCycle and priority Environment Volumes | `partial` | `targeted_pass_2026-11-19` | [Specification / QA](environment/TIMECYCLE_MILESTONE_IMPLEMENTATION_QA_2026-11-19.md); [sky_environment.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/sky_environment.hpp), [sky_environment_volumes.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/sky_environment_volumes.hpp), [sky_timecycle_profile.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/sky_timecycle_profile.hpp) | [sky_environment_volumes_smoke.cpp](../tests/sky_environment_volumes_smoke.cpp), [sky_nightcity_traversal_smoke.cpp](../tests/sky_nightcity_traversal_smoke.cpp) | Native observer traversal passed; full player/Jolt/weather GPU and audio acceptance remains pending. |
| `render.vfx_particles` — Bounded CPU weather/fire/particle systems and GPU sprites | `partial` | `source+test_defined` | [Specification / QA](environment/TIMECYCLE_MILESTONE_IMPLEMENTATION_QA_2026-11-19.md); [vfx_domain_systems.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/vfx_domain_systems.hpp) | [vfx_gpu_d3d12_smoke.cpp](../tests/vfx_gpu_d3d12_smoke.cpp), [vfx_gpu_vulkan_smoke.cpp](../tests/vfx_gpu_vulkan_smoke.cpp) | Rain collision splashes/wet materials not implemented to production criteria. |
| `render.visibility_pass` — Conservative CPU VisibilityPass | `partial` | `targeted_pass_2026-11-19` | [Specification / QA](rendering/FRAME_QOS_STREAM_BUDGET_VISIBILITY_P0_2026-11-19.md); [visibility_pass.hpp](../engine/northstarcpp/modules/render/shared/occlusion/visibility_pass.hpp), [viewport_draw.cpp](../engine/northstarcpp/modules/viewport/viewport_draw.cpp) | [frame_qos_visibility_smoke.cpp](../tests/frame_qos_visibility_smoke.cpp) | No Hi-Z GPU occlusion/native mesh bounds; real-world FPS improvement not measured. |
| `render.vulkan` — Vulkan provider | `partial` | `targeted_pass_2026-11-19` | [Specification / QA](environment/TIMECYCLE_MILESTONE_IMPLEMENTATION_QA_2026-11-19.md); [renderer_frame.cpp](../engine/northstarcpp/modules/render/vulkan/renderer_frame.cpp) | [render_vulkan_smoke.cpp](../tests/render_vulkan_smoke.cpp), [sky_gpu_dynamics_smoke.cpp](../tests/sky_gpu_dynamics_smoke.cpp) | Sky luminance/cloud pixel disparity vs D3D12 remains; no complete rendering parity. |

### Physics / Gameplay (8)

| ID / capability | State | Evidence | Owner and source | Tests | Limit |
| --- | --- | --- | --- | --- | --- |
| `gameplay.animation` — Skeletal animation and Animation Graph/IK | `partial` | `source+test_defined` | [Specification / QA](animation/ANIMATION_GRAPH_ARCHITECTURE_2026-11-17.md); [animation](../engine/northstarcpp/modules/animation) | [scene_animation_smoke.cpp](../tests/scene_animation_smoke.cpp), [character_prefab_animation_smoke.cjs](../tests/character_prefab_animation_smoke.cjs) | Live character continuity across full gameplay and root-motion parity are not certified. |
| `gameplay.camera` — Camera view targets, presets and collision | `partial` | `source+test_defined` | [Specification / QA](camera/CAMERA_SYSTEM.md); [camera.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/camera.hpp) | [camera_owner_clearance_smoke.cpp](../tests/camera_owner_clearance_smoke.cpp), [camera_view_target_gpu_smoke.cpp](../tests/camera_view_target_gpu_smoke.cpp) | In-game first-person/vehicle and manual GPU acceptance remain separate. |
| `gameplay.navigation` — NavMesh, NPC routing and crowd steering | `partial` | `source+test_defined` | [Specification / QA](ai/GAMEPLAY_FRAMEWORK_NAVMESH_CAMERA_NPC_QA_2026-11-18.md); [navigation_navmesh.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/navigation_navmesh.hpp) | [navigation_navmesh_smoke.cpp](../tests/navigation_navmesh_smoke.cpp), [navigation_crowd_smoke.cpp](../tests/navigation_crowd_smoke.cpp) | Multilevel navmesh, high-density crowd and sector transitions need live tests. |
| `gameplay.player` — PlayerController, Pawn, CharacterMotor and camera rig | `partial` | `source+test_defined` | [Specification / QA](gameplay/GAMEPLAY_FRAMEWORK_PRODUCTION_GATES_2026-11-18.md); [player_character_components.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/player_character_components.hpp) | [player_action_events_smoke.cpp](../tests/player_action_events_smoke.cpp), [player_blueprint_physics_smoke.cpp](../tests/player_blueprint_physics_smoke.cpp) | Full animation/possession/collision acceptance and Unreal parity are not established. |
| `gameplay.vehicles` — Jolt vehicle dynamics, occupants, lanes and signals | `partial` | `source+test_defined` | [Specification / QA](vehicles/VEHICLE_TRAFFIC_DAMAGE_FRAMES_QA_2026-11-19.md); [vehicle_service.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/vehicle_service.hpp), [physics_vehicle_frame_plugin.h](../engine/northstarcpp/modules/api/include/northstarcpp/physics_vehicle_frame_plugin.h) | [vehicle_runtime_domains_smoke.cpp](../tests/vehicle_runtime_domains_smoke.cpp), [jolt_vehicle_integration_smoke.cpp](../tests/jolt_vehicle_integration_smoke.cpp) | Lane-aware crowd traffic, AI intersections and Night City passenger p99 remain open. |
| `gameplay.weapons` — FPS weapons, pickups, grip and bullet effects | `partial` | `source+test_defined` | [Specification / QA](gameplay/GAMEPLAY_FRAMEWORK_PRODUCTION_GATES_2026-11-18.md); [fps_weapon_effects.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/fps_weapon_effects.hpp) | [fps_weapon_effects_smoke.cpp](../tests/fps_weapon_effects_smoke.cpp), [pistol_fullsize_prefab_smoke.py](../tests/pistol_fullsize_prefab_smoke.py) | Weapon aim/grip/readback and pickup physical scale still require end-to-end checks. |
| `physics.bullet` — Retained legacy Bullet provider source | `experimental` | `source_only` | [Specification / QA](architecture/ARCHITECTURE.md); [bullet](../engine/northstarcpp/modules/physics/bullet) | — | Retained source is not a registered or buildable provider in the current CMake configuration. Jolt is the only supported physics provider. |
| `physics.jolt` — Jolt physics and collision residency | `partial` | `source+test_defined` | [Specification / QA](gameplay/GAMEPLAY_FRAMEWORK_PRODUCTION_GATES_2026-11-18.md); [jolt.cpp](../engine/northstarcpp/modules/physics/jolt/jolt.cpp) | [physics_residency_smoke.cpp](../tests/physics/physics_residency_smoke.cpp), [jolt_vehicle_integration_smoke.cpp](../tests/jolt_vehicle_integration_smoke.cpp) | Crowded world and complete physical character/vehicle gameplay QA remain incomplete. |

### Audio / UI (4)

| ID / capability | State | Evidence | Owner and source | Tests | Limit |
| --- | --- | --- | --- | --- | --- |
| `audio.mixer` — NorthStar Audio multivoice and NAC playback | `implemented` | `source+test_defined` | [Specification / QA](audio/AUDIO_PROVIDER_FOUNDATION_2026-11-15.md); [native_mixer.cpp](../engine/northstarcpp/modules/audio/northstar/native_mixer.cpp) | [northstar_audio_mixer_smoke.cpp](../tests/northstar_audio_mixer_smoke.cpp), [audio_provider_smoke.cpp](../tests/audio_provider_smoke.cpp) | Actual hardware playback and all 3D spatial profiles still require acceptance. |
| `audio.underwater` — Underwater DSP optional Audio ABI v3 | `partial` | `targeted_pass_2026-11-19` | [Specification / QA](environment/TIMECYCLE_MILESTONE_IMPLEMENTATION_QA_2026-11-19.md); [audio_environment_plugin.h](../engine/northstarcpp/modules/api/include/northstarcpp/audio_environment_plugin.h), [native_mixer.cpp](../engine/northstarcpp/modules/audio/northstar/native_mixer.cpp) | [audio_environment_mixer_smoke.cpp](../tests/audio_environment_mixer_smoke.cpp) | PCM attenuation/recovery tested; speaker capture, reverb and water optics not verified. |
| `audio.weather` — Recorded NAC weather playback synchronized with SkyEnvironment | `partial` | `source+test_defined` | [Specification / QA](audio/GTAV_WEATHER_AUDIO_LOCAL_IMPORT.md); [weather_audio.js](../engine/northstarcpp/resources/sharedAssets/api/sky/weather_audio.js), [bootstrap.js](../engine/northstarcpp/resources/sharedAssets/api/northstar/bootstrap.js) | [weather_audio_recorded_smoke.cjs](../tests/weather_audio_recorded_smoke.cjs), [weather_audio_native_smoke.py](../tests/weather_audio_native_smoke.py) | Local report covers script-injected Player playback; built-in production SDK startup, subjective acoustic acceptance and third-party distribution rights remain outstanding. Procedural weather sound generator removed. |
| `ui.native` — engine.ui native layout, input and overlays | `partial` | `source+test_defined` | [Specification / QA](ui/UI_API.md); [ui.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/ui.hpp) | [ui_native_smoke.cpp](../tests/ui_native_smoke.cpp), [ui_interaction_runtime_smoke.py](../tests/ui_interaction_runtime_smoke.py) | GPU compositing, IME/scroll and complete Flex/Grid are not certified. |

### Editor / Tools (6)

| ID / capability | State | Evidence | Owner and source | Tests | Limit |
| --- | --- | --- | --- | --- | --- |
| `editor.api` — Editor-only scene queries, material/command API and reflection | `partial` | `source+test_defined` | [Specification / QA](scripting/EDITOR_ENGINE_API_SCENE_QUERY_ASSET_METADATA_STAGE6_2026-11-19.md); [editor_scene_query_api.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/editor_scene_query_api.hpp), [editor_commands_api.hpp](../engine/northstarcpp/modules/api/include/northstarcpp/editor_commands_api.hpp) | [editor_scene_api_thread_smoke.cpp](../tests/editor_scene_api_thread_smoke.cpp), [engine_api_registry_smoke.cpp](../tests/engine_api_registry_smoke.cpp) | Not all native tools migrated; editor permission scope does not expose writes to Player. |
| `editor.assets` — Dual-root Content Browser and asset inspection | `partial` | `source+test_defined` | [Specification / QA](editor/QT_CONTENT_BROWSER.md); [qt_content_browser.cpp](../engine/northstarcpp/modules/editor/qt_content_browser.cpp), [qt_content_browser.hpp](../engine/northstarcpp/modules/editor/qt_content_browser.hpp), [qt_editor_window_inspector_workspace.cpp](../engine/northstarcpp/modules/editor/qt_editor_window_inspector_workspace.cpp) | [editor_asset_thumbnails_smoke.cpp](../tests/editor_asset_thumbnails_smoke.cpp), [qt_material_asset_dialog_smoke.cpp](../tests/qt_material_asset_dialog_smoke.cpp) | Very large NEF8 collections and full save/rename workflows need QA. |
| `editor.materials` — Material Library / YMAT multi-entry edit & graph | `partial` | `source+test_defined` | [Specification / QA](materials/YMAT_MULTI_ENTRY_EDITABLE_MATERIAL_EDITOR_QA_2026-11-15.md); [material_ymat_authoring.cpp](../engine/northstarcpp/modules/host/material_ymat_authoring.cpp) | [qt_material_library_edit_smoke.cpp](../tests/qt_material_library_edit_smoke.cpp), [material_graph_v3_smoke.cpp](../tests/material_graph_v3_smoke.cpp) | Live GPU material visual, every YMAT entry save/persistence not proven for all assets. |
| `editor.pie` — Play-in-Editor and full-window gameplay handoff | `partial` | `source+test_defined` | [Specification / QA](gameplay/GAMEPLAY_FRAMEWORK_PRODUCTION_GATES_2026-11-18.md); [qt_editor_window_play.cpp](../engine/northstarcpp/modules/editor/qt_editor_window_play.cpp) | [qt_pie_command_state_smoke.cpp](../tests/qt_pie_command_state_smoke.cpp) | Complete UI capture/escape/restore from live Night City still pending. |
| `editor.qt` — Qt Editor, dockable viewport and authoring | `partial` | `source+test_defined` | [Specification / QA](CURRENT_STATUS.md); [qt_editor_main.cpp](../engine/northstarcpp/modules/editor/qt_editor_main.cpp), [qt_editor_viewport.cpp](../engine/northstarcpp/modules/editor/qt_editor_viewport.cpp), [editor_outliner_reparent.hpp](../engine/northstarcpp/modules/editor/editor_outliner_reparent.hpp), [qt_editor_window_outliner.cpp](../engine/northstarcpp/modules/editor/qt_editor_window_outliner.cpp) | [qt_editor_workflow_ux_smoke.cpp](../tests/qt_editor_workflow_ux_smoke.cpp), [qt_editor_gizmo_smoke.cpp](../tests/qt_editor_gizmo_smoke.cpp), [editor_outliner_reparent_smoke.cpp](../tests/editor_outliner_reparent_smoke.cpp) | Manual create→edit→Play→export QA and GPU readback pending. |
| `editor.timecycle` — TimeCycle Qt timeline/volume XML editor | `partial` | `targeted_pass_2026-11-19` | [Specification / QA](environment/TIMECYCLE_MILESTONE_IMPLEMENTATION_QA_2026-11-19.md); [qt_sky_timecycle_editor.hpp](../engine/northstarcpp/modules/editor/qt_sky_timecycle_editor.hpp) | [sky_timecycle_qt_timeline_smoke.cpp](../tests/sky_timecycle_qt_timeline_smoke.cpp) | Offscreen Qt scrub/Save/Cancel passed; actual GPU viewport image acceptance missing. |

### Release (1)

| ID / capability | State | Evidence | Owner and source | Tests | Limit |
| --- | --- | --- | --- | --- | --- |
| `release.package` — Reproducible CMake/CTest and package gate | `blocked` | `source+known_open_gates` | [Specification / QA](release/NORTHSTARCPP_1_0_EXECUTION_PLAN_2026-11-18.md); [build_dist.py](../tools/build_dist.py) | [test_provider_catalog_sync.py](../tests/test_provider_catalog_sync.py) | No clean-machine acceptance; D3D12 crash and renderer parity block release 1.0. |

## Provider/module ownership (derived)

This table is derived only from the existing architecture module catalog.
The presence of a CMake target **does not** mean a provider is
currently selected or has passed runtime substitution tests.

| Module ID | Capability ID | CMake target(s) | Classification |
| --- | --- | --- | --- |
| `assets_directory` | `engine.assets` | `northstarcpp_assets_directory` | provider |
| `audio_northstar` | `engine.audio` | `northstarcpp_audio_northstar` | provider |
| `ecs_flecs` | `engine.ecs` | `northstarcpp_ecs_flecs` | provider |
| `geometry` | `engine.geometry` | `northstarcpp_geometry` | provider |
| `input_win32` | `engine.input` | `northstarcpp_input_win32` | provider |
| `logger_multisink` | `engine.logger` | `northstarcpp_logger_multisink` | provider |
| `perlin_improved` | `engine.perlin` | `northstarcpp_perlin_improved` | provider |
| `physics_jolt` | `engine.physics` | `northstarcpp_physics_jolt` | provider |
| `render_d3d11` | `engine.render` | `northstarcpp_render_d3d11` | provider |
| `render_d3d12` | `engine.render` | `northstarcpp_render_d3d12` | provider |
| `render_vulkan` | `engine.render` | `northstarcpp_render_vulkan` | provider |
| `scripting_v8` | `engine.scripting` | `northstarcpp_scripting_v8` | optional_provider |
| `scripting_v8_sidecar` | `engine.scripting` | `scripting_v8_sidecar` | optional_provider |
| `time_qpc` | `engine.time` | `northstarcpp_time_qpc` | provider |

## Source-of-truth rules

The module registry, capability registry and generated index have
non-overlapping responsibilities. A dated engineering report is a
historical record and may conflict with a later current state.
This inventory is updated **only** when source paths, tests and
limitations are verified against the relevant build.
Current production blockers and certification remain in
[Current Status](CURRENT_STATUS.md); the release exit criteria remain
in [1.0 Execution Plan](release/NORTHSTARCPP_1_0_EXECUTION_PLAN_2026-11-18.md).

To refresh the generated documents:

```powershell
python tools/capability_registry.py --write
python tools/capability_registry.py --feature render.vulkan
python tools/capability_registry.py --feature editor.api --json
python tools/docs_audit.py --write-index
python tools/docs_audit.py --check
```

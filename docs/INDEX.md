# NorthStarCpp — Documentation Index

> Generated using `python tools/docs_audit.py --write-index`.
> Do not edit this inventory manually. See [Documentation Policy](DOC_POLICY.md).

## Where to start

Use [Capability Registry](CAPABILITIES.md) for source-backed features,
[Current Status](CURRENT_STATUS.md) for release risk summaries,
[Quick Start](START_HERE.md) for builds, and
[Architecture](architecture/ARCHITECTURE.md) for provider boundaries.
Dated reports preserve historical evidence and are not current specifications.

## Canonical and maintained references

| Document | Responsibility |
| --- | --- |
| [INDEX.md](INDEX.md) | Full documentation catalog (generated) |
| [CAPABILITIES.md](CAPABILITIES.md) | Source-backed feature inventory and provider register (generated) |
| [DOC_POLICY.md](DOC_POLICY.md) | Documentation style, ownership and historical evidence |
| [CURRENT_STATUS.md](CURRENT_STATUS.md) | Current engineering status and release acceptance |
| [START_HERE.md](START_HERE.md) | Supported build and launch guide |
| [ARCHITECTURE.md](architecture/ARCHITECTURE.md) | Architecture and dependency boundaries |
| [MODULES.md](architecture/MODULES.md) | Provider plugin and ABI contracts |
| [ENGINE_LAYOUT.md](architecture/ENGINE_LAYOUT.md) | Source layout and migration provenance |
| [SCRIPTING_API.md](scripting/SCRIPTING_API.md) | Native scripting contract |
| [SCENE_V3_STREAMING.md](world/SCENE_V3_STREAMING.md) | Scene V3 and streaming |
| [PREFABS.md](gameplay/PREFABS.md) | Prefab format and authoring |
| [CAMERA_SYSTEM.md](camera/CAMERA_SYSTEM.md) | Camera API |
| [VEHICLE_SYSTEM.md](vehicles/VEHICLE_SYSTEM.md) | Vehicle API |
| [UI_API.md](ui/UI_API.md) | UI API |
| [NAC_FORMAT_V1.md](audio/NAC_FORMAT_V1.md) | Audio NAC format |
| [YMAT_XML_ONLY_MIGRATION_2026-11-18.md](materials/YMAT_XML_ONLY_MIGRATION_2026-11-18.md) | XML YMAT migration and format acceptance |
| [ASSET_PIPELINE_P1_FOUNDATION_2026-11-18.md](assets/ASSET_PIPELINE_P1_FOUNDATION_2026-11-18.md) | Asset Pipeline and DDC foundation |
| [GAMEPLAY_FRAMEWORK_PRODUCTION_GATES_2026-11-18.md](gameplay/GAMEPLAY_FRAMEWORK_PRODUCTION_GATES_2026-11-18.md) | Dated gameplay test evidence |
| [NORTHSTARCPP_1_0_EXECUTION_PLAN_2026-11-18.md](release/NORTHSTARCPP_1_0_EXECUTION_PLAN_2026-11-18.md) | Release acceptance criteria |
| [DISTRIBUTION.md](release/DISTRIBUTION.md) | Packaging and distribution |
| [AUTHORSHIP.md](release/AUTHORSHIP.md) | Authorship and third-party notices |

## Subject directories

| Subject | Directory | Documents |
| --- | --- | ---: |
| AI / Navigation | [ai/](ai/) | 3 |
| Animation / Characters | [animation/](animation/) | 39 |
| Architecture / Core | [architecture/](architecture/) | 22 |
| Assets / VFS / NSP | [assets/](assets/) | 20 |
| Audio / NAC | [audio/](audio/) | 8 |
| Camera / Cinematics | [camera/](camera/) | 3 |
| Characters | [characters/](characters/) | 3 |
| Editor / Tools | [editor/](editor/) | 55 |
| Sky / Weather / TimeCycle | [environment/](environment/) | 26 |
| Gameplay / Player / Weapons | [gameplay/](gameplay/) | 21 |
| Historical Archive | [history/](history/) | 2 |
| Materials / Shaders | [materials/](materials/) | 25 |
| Physics / Collisions | [physics/](physics/) | 15 |
| Release / QA / Documentation | [release/](release/) | 21 |
| Render | [render/](render/) | 7 |
| Rendering / GPU | [rendering/](rendering/) | 43 |
| Other reference | unclassified root files | 7 |
| Scene | [scene/](scene/) | 2 |
| Scripting / API | [scripting/](scripting/) | 47 |
| UI / HUD | [ui/](ui/) | 11 |
| Vehicles / Traffic | [vehicles/](vehicles/) | 12 |
| VFX / Particles | [vfx/](vfx/) | 4 |
| World / Scenes | [world/](world/) | 10 |

## Dated engineering reports and historical notes

Reports remain intact for provenance and original QA data.
Later findings do not retroactively overwrite earlier test evidence.

### AI / Navigation (3)

- [NorthStarCpp Gameplay Framework — navigation, camera GPU and NPC acceptance](ai/GAMEPLAY_FRAMEWORK_NAVMESH_CAMERA_NPC_QA_2026-11-18.md)
- [KaylaNightCity — NPC deformation and sliding diagnosis / repair](ai/NIGHTCITY_NPC_RUNTIME_SKIN_FIX_2026-11-18.md)
- [NPC navigation and groups](ai/NPC_NAVIGATION_GROUPS.md)

### Animation / Characters (39)

- [AbbyPistolDemo — ADS hand/grip sightline visibility](animation/ABBY_ADS_HAND_GRIP_VISIBILITY_2026-11-17.md)
- [Abby: YCD animation inventory, physics events and play-mode integration](animation/ABBY_ANIMATIONS_PLAYER_ACTIONS_2026-11-18.md)
- [Abby duplication and FPS remediation — NorthStarCpp (2026-11-16)](animation/ABBY_DUPLICATION_GPU_SKINNING_FIX_2026-11-16.md)
- [Abby motion-derived gait speeds — NorthStarCpp (2026-11-18)](animation/ABBY_GAIT_MEASUREMENT_AND_MOTOR_CALIBRATION_2026-11-18.md)
- [Abby native ICE reconstruction and grounded sole acceptance — 2026-11-22](animation/ABBY_ICE_DECODE_FOOT_CONTACT_QA_2026-11-22.md)
- [Abby locomotion facing — NorthStarCpp 2026](animation/ABBY_MOVEMENT_FACING_2026-11-14.md)
- [Abby animation transfer — NorthStar-native asset namespace](animation/ABBY_NORTHSTAR_TRANSFER_AND_NAMESPACE_2026-11-22.md)
- [Abby animation sources and continuity — 2026-11-21](animation/ABBY_ORIGINAL_ICE_AND_TRANSITION_CONTINUITY_2026-11-21.md)
- [AbbyPistolDemo — воспроизводимое исправление запуска](animation/ABBY_PISTOL_DEMO_LAUNCH_FIX_2026-11-17.md)
- [AbbyPistolDemo — Vulkan floor near-plane and Deck repair](animation/ABBY_PISTOL_FLOOR_VULKAN_NEAR_CLIP_2026-11-18.md)
- [Abby pistol socket / skinned-mesh basis fix](animation/ABBY_PISTOL_SOCKET_WORLD_BASIS_FIX_2026-11-17.md)
- [Abby / NorthStarCpp: eliminate bind/T-pose flashes](animation/ABBY_POSE_CONTINUITY_2026-11-18.md)
- [Abby — YMT/YCD Quaternion Convention and Anatomical Pose Fix](animation/ABBY_QUATERNION_POSE_FIX_2026-11-14.md)
- [Abby skinning deformation — helper-rig synchronization](animation/ABBY_SKINNING_HELPER_SYNC_2026-11-14.md)
- [NorthStarCpp 0.6.2 — True First Person Body + Weapon Grip Target](animation/ABBY_TRUE_FIRST_PERSON_GRIP_2026-11-17.md)
- [Abby — two-hand pistol pose and first-person skinning correction](animation/ABBY_TWO_HAND_PISTOL_IK_2026-11-16.md)
- [NorthStarCpp — Animation Graph v1 (2026-11-17)](animation/ANIMATION_GRAPH_ARCHITECTURE_2026-11-17.md)
- [NorthStarCpp Animation — reference review and runtime optimization](animation/ANIMATION_REFERENCE_OPTIMIZATION_2026-11-17.md)
- [Native BlendSpace2D, stride warping and moving-support locomotion](animation/BLENDSPACE_2D_SUPPORT_RELATIVE_2026-11-22.md)
- [Canonical Skeleton / Weapon Grip / ADS — 2026-11-17](animation/CANONICAL_SKELETON_WEAPON_GRIP_2026-11-17.md)
- [NorthStarCpp — Unified Character Prefab and Animation Manifests](animation/CHARACTER_PREFAB_MANIFEST_MIGRATION_2026-11-19.md)
- [Endorphin: velocity-driven directional locomotion (2026-11-22)](animation/DIRECTIONAL_LOCOMOTION_ENDORPHIN_2026-11-22.md)
- [Ellie native import — full-resolution texture and shading QA (2026-11-17)](animation/ELLIE_FULLRES_QUALITY_2026-11-17.md)
- [NorthStar Endorphin — locomotion and animation-driven facing (2026-11-21)](animation/ENDORPHIN_ANIMATION_MOTION_2026-11-21.md)
- [Endorphin: Native YCD Foot Contacts / Grounded IK (2026-11-21)](animation/ENDORPHIN_FOOT_CONTACTS_2026-11-21.md)
- [Endорфин — Player lifecycle (2026-11-21)](animation/ENDORPHIN_PLAYER_LIFECYCLE_2026-11-21.md)
- [Endorphin — Native Ragdoll and Foot-Sole QA (2026-11-21)](animation/ENDORPHIN_RAGDOLL_AND_SOLE_QA_2026-11-21.md)
- [NorthStarCpp — Grounded Locomotion / Look-at / Vehicle IK](animation/GROUNDED_LOCOMOTION_POSTURE_IK_2026-11-17.md)
- [Native animation -> NorthStarCpp YCD conversion and integration](animation/native_animation_ycd_integration_2026-11-18.md)
- [Native Skeletal Model Pipeline — 2026-11-15](animation/NATIVE_SKELETAL_MODEL_PIPELINE_2026-11-15.md)
- [NorthStarCpp — Reusable XML UI components, events, breakpoints, animation](animation/NUI_COMPONENTS_ACTIONS_RESPONSIVE_ANIMATION_2026-11-17.md)
- [Original ICE/RAWCHANNELS → NorthStar YCD: verified status](animation/ORIGINAL_ICE_YCD_IMPORT.md)
- [NorthStarCpp — IK reference review and procedural IK integration](animation/PROCEDURAL_IK_REFERENCE_2026-11-17.md)
- [NorthStarCpp: Root Motion / Skeletal Viewport / Prefab / Script Assets QA](animation/ROOT_MOTION_SKELETAL_PREFAB_SCRIPTS_QA_2026-11-18.md)
- [NorthStarCpp — Scene Transform Animation Runtime](animation/SCENE_ANIMATION_RUNTIME.md)
- [Native ICE and ANIMMAGICSTR animation integration status](animation/tlou2_native_animation_decoder_status.md)
- [TLOU2 Remastered native animation sources](animation/tlou2_native_animation_sources.md)
- [TLOU2 Remastered — оригинальные анимации перезарядки Эбби](animation/TLOU2R_ABBY_PISTOL_RELOAD_SOURCE_2026-11-19.md)
- [The Last of Us Part II Remastered — локальное извлечение анимаций Элли и Айзека](animation/TLOU2R_ELLIE_ISAAC_NATIVE_ANIMATIONS_2026-11-18.md)

### Architecture / Core (22)

- [NorthStar Engine — Native Modular Character Appearance (0.8.0-alpha)](architecture/CHARACTER_MODULAR_APPEARANCE.md)
- [NorthStarCpp: Single Canonical Core Math Foundation](architecture/CORE_MATH_FOUNDATION_2026-11-20.md)
- [NorthStarCpp — Core Math Migration P0/P1](architecture/CORE_MATH_MIGRATION_P0_P1_2026-11-20.md)
- [NorthStarCpp BugTrap — Windows crash reporting](architecture/CRASH_REPORTING.md)
- [NorthStarCpp — ECS Provider and Scene Ownership](architecture/FLECS_ECS.md)
- [NorthStarCpp — GTA V Source Architecture: Capability Gap Audit](architecture/GTAV_REFERENCE_GAP_AUDIT_2026-11-19.md)
- [NorthStarCpp legacy retirement — 2026-11-23](architecture/LEGACY_RETIREMENT_2026-11-23.md)
- [NorthStarCpp — `engine.logger` (ABI 1)](architecture/LOGGER.md)
- [NorthStarCpp: P0 runtime World Origin × Streaming/Physics × Frame Task Graph](architecture/P0_FRAME_PUBLICATION_GATE_2026-11-20.md)
- [NorthStarCpp — CharacterMotor migration and safe World Origin runtime boundary](architecture/P0_MOTOR_MIGRATION_WORLD_ORIGIN_RUNTIME_2026-11-20.md)
- [NorthStarCpp — P0 Physics and V8 Spatial Runtime Validation](architecture/P0_PHYSICS_SCRIPT_RUNTIME_VALIDATION_2026-11-20.md)
- [NorthStarCpp — P0 Runtime Coordination, 2026-11-20](architecture/P0_RUNTIME_COORDINATION_IMPLEMENTATION_2026-11-20.md)
- [NorthStarCpp P0 — SimulationClock, ECS Rebase and Unified Resource Lifecycle Foundation](architecture/P0_SIMULATION_CLOCK_ECS_REBASE_RESOURCE_LIFECYCLE_2026-11-20.md)
- [NorthStarCpp — engine.perlin (ABI 1)](architecture/PERLIN_API.md)
- [Perlin Integration — Sky, Clouds, World, JSON Bridge](architecture/PERLIN_INTEGRATION.md)
- [NorthStarCpp — Place Actors Panel / Scene Camera & Light Entities](architecture/PLACE_ACTORS_PANEL_2026-11-16.md)
- [NorthStarCpp vs GTA V/RAGE — architecture transfer decisions](architecture/RAGE_NORTHSTAR_IMPLEMENTATION_DECISIONS_2026-11-20.md)
- [NorthStarCpp vs GTA V / RAGE — Evidence-Based Architecture Gap Matrix](architecture/RAGE_VS_NORTHSTAR_GAP_ANALYSIS_2026-11-20.md)
- [NorthStarCpp — Startup Diagnostics and Boot Report](architecture/STARTUP_DIAGNOSTICS_AND_BOOT_REPORT_2026-11-15.md)
- [NorthStarCpp — Workspace Migration Wave 1](architecture/WORKSPACE_MIGRATION_WAVE1_2026-11-20.md)
- [NorthStarCpp — Workspace Migration Wave 2](architecture/WORKSPACE_MIGRATION_WAVE2_2026-11-20.md)
- [NorthStarCpp — Workspace Navigation and Ownership](architecture/WORKSPACE_NAVIGATION.md)

### Assets / VFS / NSP (20)

- [NorthStarCpp — Asset Streaming performance and NEF8 decoder stabilization](assets/ASSET_STREAMING_STABILITY_AND_PERFORMANCE_2026-11-14.md)
- [GPU Asset Residency P0 — NorthStarCpp](assets/GPU_ASSET_RESIDENCY_P0_2026-11-20.md)
- [KaylaNightCity P0 — Player and Asset Pipeline diagnostics](assets/KAYLANIGHTCITY_P0_DIAGNOSTICS_2026-11-22.md)
- [NorthStarCpp Native Model Pipeline — 2026-11-14](assets/NATIVE_MODEL_PIPELINE_2026-11-14.md)
- [P0: NEF8 catalog parallel indexing + Qt Editor scene-parent QA](assets/NEF8_CATALOG_P0_PARALLEL_QA_2026-11-16.md)
- [NEF8 Scene ListFile v2 — implementation and QA](assets/NEF8_SCENE_V2_QA_2026-11-14.md)
- [NEF8 World Partition / VFS Integration Verification](assets/NEF8_WORLDPARTITION_VFS_INTEGRATION_2026-11-14.md)
- [NEF8 YDD/YTD ListFile browsing — NorthStarCpp](assets/NEF8_YDD_YTD_VIRTUAL_DIRECTORIES_2026-11-14.md)
- [NorthStarCpp - NEF8 YTD texture color correction](assets/NEF8_YTD_TEXTURE_COLOR_FIX_2026-11-14.md)
- [NorthStarCpp — Frame Builder, RuntimeServices, DDC and Tasks](assets/NORTHSTAR_FRAME_RUNTIME_DDC_TASKS_2026-11-17.md)
- [NorthStarCpp — immutable NSP publication and Editor VFS hot-swap](assets/NSP_VERSIONED_HOT_SWAP_2026-11-19.md)
- [NorthStarCpp — Recoverable Asset Source Failures](assets/RECOVERABLE_ASSET_SOURCE_FAILURES_2026-11-14.md)
- [NorthStar sharedAssets — layout audit and migration (2026-11-23)](assets/SHARED_ASSETS_LAYOUT_2026-11-23.md)
- [NorthStarCpp shared asset layout and source/runtime ownership](assets/SHARED_ASSETS_ORGANIZATION_2026-11-19.md)
- [NorthStarCpp — audit of sharedAssets runtime relationships (2026-11-19)](assets/SHARED_ASSETS_RUNTIME_API_AUDIT_2026-11-19.md)
- [NorthStarCpp — static OBJ mesh pipeline (initial P1 milestone)](assets/STATIC_MESH_OBJ_PIPELINE.md)
- [NorthStarCpp — streaming(3).zip architecture audit](assets/STREAMING3_REFERENCE_AUDIT_2026-11-20.md)
- [The Rust Sea — Asset Research (Historical Reference)](assets/THE_RUST_SEA_ASSET_RESEARCH_2026-11-17.md)
- [NorthStarCpp VFS, sharedAssets, and project scripts](assets/VFS_SHARED_ASSETS.md)
- [NorthStarCpp — World Surface Texturing Integration](assets/WORLD_SURFACES_YTD_INTEGRATION_2026-11-14.md)

### Audio / NAC (8)

- [NorthStar: root events and player footsteps](audio/AUDIO_EVENTS_FOOTSTEPS_2026-11-15.md)
- [engine.audio — extensible provider foundation (2026-11-15)](audio/AUDIO_PROVIDER_FOUNDATION_2026-11-15.md)
- [NorthStar — Player footsteps/V8 acceptance (2026-11-15)](audio/FOOTSTEPS_RUNTIME_ACCEPTANCE_2026-11-15.md)
- [NorthStar — Local GTA V weather audio integration](audio/GTAV_WEATHER_AUDIO_LOCAL_IMPORT.md)
- [Footsteps NAC — NEF8 migration, 2026-11-15](audio/NAC_FOOTSTEPS_IMPORT_2026-11-15.md)
- [Pistol audio import — XVAG -> NEF8/NAC (2026-11-16)](audio/PISTOL_AUDIO_NAC_IMPORT_2026-11-16.md)
- [NorthStar — causal, scene-owned spatial sound](audio/SCENE_CAUSAL_SPATIAL_AUDIO_2026-11-23.md)
- [Weapon muzzle, translucent VFX and physical casing contacts — 2026-11-17](audio/WEAPON_MUZZLE_GPU_CASING_AUDIO_2026-11-17.md)

### Camera / Cinematics (3)

- [Native Camera & Cutscene System — implementation status](camera/CAMERA_CUTSCENES_2026-11-16.md)
- [Camera Director 2.2 — Physics, World Partition and Qt Camera Studio](camera/CAMERA_DIRECTOR_STREAMING_PRESETS_QT_2026-11-15.md)
- [Native Camera 2.1 — Stabilization and Gameplay Motion](camera/CAMERA_MOTION_MODERNIZATION_2026-11-15.md)

### Characters (3)

- [CP77 Appearance QA — 2026-11-26](characters/CP77_APPEARANCE_PRODUCTION_QA_2026-11-26.md)
- [NorthStar CP77 Mass Appearance Import — 2026-11-26](characters/CP77_MASS_APPEARANCE_IMPORT_2026-11-26.md)
- [NorthStar — CP77 wardrobe expansion and head-look parity (2026-11-26)](characters/CP77_WARDROBE_HEAD_LOOK_2026-11-26.md)

### Editor / Tools (55)

- [NorthStar Qt Editor — Text Document Tabs / IntelliSense / GLSL](editor/ASSET_BROWSER_CODE_EDITOR_PHASE2_2026-11-16.md)
- [Asset Browser PNG relocation and YMT/YCD entry icons](editor/ASSET_BROWSER_ICON_RELOCATION_AND_NEF8_ENTRIES_2026-11-15.md)
- [Asset Browser: Markdown preview and JavaScript/GLSL source editor](editor/ASSET_BROWSER_TEXT_AUTHORING_2026-11-16.md)
- [NorthStarCpp ContentBrowser — Project and Engine Shared Roots](editor/CONTENT_BROWSER_DUAL_ROOTS_2026-11-15.md)
- [ContentBrowser — Engine-Owned Qt Editor Dock](editor/CONTENT_BROWSER_EDITOR_DOCK_2026-11-15.md)
- [NorthStarCpp — Content Browser navigation persistence](editor/CONTENT_BROWSER_NAVIGATION_PERSISTENCE_2026-11-17.md)
- [NorthStar Content Browser — UE 5.3.2 parity, phase P1](editor/CONTENT_BROWSER_UE53_P1_2026-11-16.md)
- [NorthStar Content Browser — UE 5.3.2 functional parity pass](editor/CONTENT_BROWSER_UE53_PARITY_2026-11-16.md)
- [NorthStarCpp Editor — Adaptive Infinite Ground Grid](editor/EDITOR_ADAPTIVE_INFINITE_GRID_2026-11-15.md)
- [NorthStarCpp Qt Editor — Missing Asset Warning Cards](editor/EDITOR_ASSET_WARNING_CARDS_2026-11-15.md)
- [NorthStarCpp — editor capability audit and implementation status](editor/EDITOR_CAPABILITIES_AUDIT_2026-11-13.md)
- [Persistent PLAYING FROM EDITOR — GPU compositor (2026-11-19)](editor/EDITOR_PIE_GPU_BADGE_2026-11-19.md)
- [NorthStarCpp — persistent "PLAYING FROM EDITOR" indicator](editor/EDITOR_PIE_PLAYING_BADGE_PERSISTENCE_2026-11-19.md)
- [NorthStarCpp Qt Editor — Pointer Camera Direction and Menu Hover](editor/EDITOR_QT_MOUSE_LOOK_AND_MENUS_2026-11-15.md)
- [NorthStarCpp Qt Editor — RMB-activated scene flight](editor/EDITOR_RMB_FLIGHT_2026-11-15.md)
- [NorthStarCpp Editor: UE-inspired authoring toolbar](editor/EDITOR_TOOLBAR_UE_STYLE_2026-11-16.md)
- [NorthStarCpp Qt Editor — Unreal-style authoring workflow upgrade](editor/EDITOR_UE_WORKFLOW_PROGRESS_2026-11-14.md)
- [NorthStarCpp Qt Editor — Details / Outliner / Batch / Shortcuts / Drag & Drop](editor/EDITOR_UX_DETAILS_OUTLINER_BATCH_2026-11-18.md)
- [NorthStarCpp Qt Editor — UX Phase 2 (UE-style workflows)](editor/EDITOR_UX_UE53_PHASE2_2026-11-18.md)
- [NorthStarCpp Qt Editor — UE 5.3.2 UX alignment](editor/EDITOR_UX_UE53_REFERENCE_2026-11-18.md)
- [Editor VFS Session Manager — 2026-11-18](editor/EDITOR_VFS_SESSION_MANAGER_2026-11-18.md)
- [NorthStarCpp — Editor Workflow QA (2026-11-28)](editor/EDITOR_WORKFLOW_QA_2026-11-28.md)
- [NorthStarCpp — Qt Editor Workspace](editor/EDITOR_WORKSPACE.md)
- [NorthStarCpp 0.6.2 — Frame Loop, Viewport and Qt Project Browser Optimization](editor/FRAME_VIEWPORT_QT_PROJECT_BROWSER_OPTIMIZATION_2026-11-17.md)
- [NorthStarCpp — Project Browser Provider Selection](editor/NORTHSTAR_PROJECT_BROWSER_PROVIDER_SELECTION_2026-11-15.md)
- [NorthStarCpp 0.6.1 — PLAYING FROM EDITOR native overlay](editor/PIE_PLAYING_FROM_EDITOR_LABEL_0_6_1_2026-11-16.md)
- [Play In Editor — Immersive Full-Editor Overlay](editor/PLAY_IN_EDITOR_IMMERSIVE_OVERLAY_2026-11-15.md)
- [NorthStarCpp — Qt Editor Play: Duplicate Asset Mount Fix](editor/PLAYER_QT_ASSETS_DUPLICATE_MOUNT_FIX_2026-11-14.md)
- [NorthStarCpp — Player/Qt Editor monolith decomposition](editor/PLAYER_QT_EDITOR_MONOLITH_DECOMPOSITION_2026-11-16.md)
- [Player SkeletalMesh visual prefab composition — 2026-11-16](editor/PLAYER_VISUAL_PREFAB_EDITOR_2026-11-16.md)
- [NorthStarCpp Project Browser — Qt 6 Widgets](editor/PROJECT_BROWSER.md)
- [Project Browser — Expanded Provider Selection (2026-11-15)](editor/PROJECT_BROWSER_PROVIDER_SETTINGS_LAYOUT_2026-11-15.md)
- [NorthStarCpp — Qt Project Browser](editor/PROJECT_BROWSER_QT.md)
- [Qt Asset Browser — Native Prefab Support](editor/QT_ASSET_BROWSER_NATIVE_PREFAB_2026-11-15.md)
- [Native Multi-Object Prefab Preview — 2026-11-15](editor/QT_ASSET_BROWSER_PREFAB_COMPOSITION_2026-11-15.md)
- [Qt text source editors — syntax highlighting, line numbers, row ruling](editor/QT_CODE_EDITOR_LINE_RULING_2026-11-16.md)
- [NorthStarCpp — Qt Content Browser](editor/QT_CONTENT_BROWSER.md)
- [NorthStar Qt Editor — Details / Properties dark theme](editor/QT_DETAILS_DARK_THEME_FIX_2026-11-15.md)
- [NorthStarCpp Qt Editor — modularization and efficiency pass](editor/QT_EDITOR_MODULARIZATION_2026-11-15.md)
- [NorthStarCpp Qt Editor-only migration](editor/QT_EDITOR_ONLY_MIGRATION_2026-11-14.md)
- [NorthStarCpp 0.4.0 - Qt Editor-only clean Release QA](editor/QT_EDITOR_ONLY_RELEASE_QA_2026-11-14.md)
- [Qt Editor — Scrollable Details | Properties Dock](editor/QT_INSPECTOR_SCROLL_DOCK_2026-11-15.md)
- [NorthStarCpp — Runtime/Qt Editor decomposition, second phase](editor/RUNTIME_EDITOR_BOOTSTRAP_WIN32_FRAME_QT_SPLIT_2026-11-16.md)
- [NorthStarCpp scene parity — sector telemetry, portal culling, Qt Outliner](editor/SCENE_PARITY_SECTOR_TELEMETRY_PORTAL_OUTLINER_2026-11-17.md)
- [NorthStar Cinematic Studio Intro — 2026-11-24](editor/STARTUP_CINEMATIC_STUDIO_INTRO_2026-11-24.md)
- [NorthStar Startup Timeline Authoring V2](editor/STARTUP_TIMELINE_AUTHORING_V2_2026-11-24.md)
- [NorthStar — Startup Timeline Visual Editor](editor/STARTUP_TIMELINE_VISUAL_EDITOR_2026-11-24.md)
- [NorthStarCpp — Unreal Engine 5.3.2 Tooling Gap Analysis](editor/TOOLS_UNREAL53_COMPARISON_2026-11-18.md)
- [NorthStarCpp Editor — P0 Mixed Details, Vulkan/D3D12 hardware QA, PIE Step](editor/UE532_EDITOR_P0_MIXED_PIE_STEP_HARDWARE_2026-11-15.md)
- [NorthStarCpp Qt Editor — UE5.3.2 parity P0/P2 implementation progress](editor/UE532_EDITOR_P0_P2_PROGRESS_2026-11-15.md)
- [NorthStar Qt Editor — Unreal Engine 5.3.2 feature-parity audit](editor/UE532_EDITOR_PARITY_AUDIT_2026-11-15.md)
- [NorthStar Editor — UE 5.3.2 architectural study and stabilization (2026-11-15)](editor/UE532_EDITOR_STABILITY_REFACTOR_2026-11-15.md)
- [NorthStarCpp — Unreal Engine 5.3.2 architecture comparison (2026-11-18)](editor/UNREAL_532_GAMEPLAY_EDITOR_PARITY_2026-11-18.md)
- [World Outliner — Compact UE-style Qt Panel](editor/WORLD_OUTLINER_QT_COMPACT_2026-11-15.md)
- [World Outliner — UE-inspired Qt Editor (2026-11-15)](editor/WORLD_OUTLINER_UNREAL_STYLE_2026-11-15.md)

### Sky / Weather / TimeCycle (26)

- [NorthStarCpp — Cloud temporal infrastructure, Vulkan per-fragment fog, GPU QA](environment/CLOUD_TEMPORAL_HISTORY_FOG_PARITY_2026-11-18.md)
- [NorthStarCPP — Engine Sky API (initial implementation)](environment/ENGINE_SKY_API_2026-11-17.md)
- [NorthStarCpp — unified atmosphere, cloud anchoring and horizon fog](environment/ENGINE_SKY_ATMOSPHERE_CLOUD_FOG_2026-11-18.md)
- [Engine Sky: project-owned source, Player/Editor parity (2026-11-18)](environment/ENGINE_SKY_PROJECT_CONTRACT_VULKAN_EDITOR_2026-11-18.md)
- [NorthStarCpp — Shared Environment Texture Import](environment/ENVIRONMENT_SHARED_TEXTURE_IMPORT_2026-11-19.md)
- [NorthStarCpp — TimeCycle Production Foundation: Environment Volumes](environment/ENVIRONMENT_VOLUMES_TIMECYCLE_2026-11-18.md)
- [NorthStarCpp — GPU Sky Atmosphere, per-frame uniforms and Vulkan asynchronous capture](environment/GPU_SKY_ATMOSPHERE_AND_VULKAN_CAPTURE_2026-11-17.md)
- [Sea of Dunes — Final Signature](environment/SEA_OF_DUNES_FINAL_SIGNATURE_2026-11-24.md)
- [Sea of Dunes — MAIN cinematic, local Release deployment](environment/SEA_OF_DUNES_MAIN_CINEMATIC_2026-11-24.md)
- [NorthStarCpp 0.7.2 — Cloud Rendering Upgrade](environment/SKY_CLOUD_VFX_0_7_2_2026-11-18.md)
- [NorthStarCpp — Engine Sky movement, scattering and shader QA](environment/SKY_DYNAMICS_SHADER_QA_2026-11-17.md)
- [NorthStar Engine — audio-synchronized startup logo](environment/STARTUP_AUDIO_REACTIVE_LOGO_2026-11-23.md)
- [Startup Cinematic V3 — 2026-11-24](environment/STARTUP_CINEMATIC_V3_2026-11-24.md)
- [Startup Cinematic V4 — 2026-11-24](environment/STARTUP_CINEMATIC_V4_2026-11-24.md)
- [Startup Cinematic V5 — Single Shot — 2026-11-24](environment/STARTUP_CINEMATIC_V5_2026-11-24.md)
- [Startup Cinematic V6 — Stable Logo Motion](environment/STARTUP_CINEMATIC_V6_2026-11-24.md)
- [Cinematic V6 local Release deployment — 2026-11-24](environment/STARTUP_CINEMATIC_V6_RELEASE_2026-11-24.md)
- [Cinematic V7 — musical score and spatial lighting](environment/STARTUP_CINEMATIC_V7_2026-11-24.md)
- [Cinematic V8.1 — optical balance and readability](environment/STARTUP_CINEMATIC_V8_2026-11-24.md)
- [NorthStar Engine — declarative startup logos](environment/STARTUP_LOGO_JSON_SCHEMA_2026-11-23.md)
- [NorthStarCpp — Startup Timeline Sequencer](environment/STARTUP_TIMELINE_SEQUENCER_2026-11-24.md)
- [NorthStarCpp — TimeCycle production milestone implementation and QA](environment/TIMECYCLE_MILESTONE_IMPLEMENTATION_QA_2026-11-19.md)
- [NorthStarCpp — TimeCycle production QA (2026-11-19)](environment/TIMECYCLE_PRODUCTION_QA_2026-11-19.md)
- [Vulkan sky / weapon particle first-shot hitch — 17 November 2026](environment/VULKAN_SKY_FX_PARITY_2026-11-17.md)
- [Weather & VFX integration — 23 November 2026](environment/WEATHER_GPU_P0_P1_2026-11-23.md)
- [NorthStarCpp 0.7.2 — Weather Surfaces and Atmospheric Rendering P1](environment/WEATHER_SURFACES_RENDERGRAPH_P1_2026-11-19.md)

### Gameplay / Player / Weapons (21)

- [NorthStarCpp — shared script weapon ballistics (2026-11-17)](gameplay/CORE_SCRIPT_WEAPON_BALLISTICS_2026-11-17.md)
- [WolvenKit / Cyberpunk 2077 — Pistol VFX analysis](gameplay/CYBERPUNK_PISTOL_FX_INTEGRATION_2026-11-17.md)
- [Engine.Weapon — weapon subsystem](gameplay/ENGINE_WEAPON_API_2026-11-18.md)
- [NorthStarCpp — Engine-owned weapon lifecycle (2026-11-17)](gameplay/ENGINE_WEAPON_CONTROLLER_2026-11-17.md)
- [NorthStar: First Person Protocol — Player Framework game migration](gameplay/FIRST_PERSON_PROTOCOL_MIGRATION_2026-11-16.md)
- [NorthStar First Playable Runtime — integration gate](gameplay/FIRST_PLAYABLE_RUNTIME_GATE_2026-11-20.md)
- [NorthStarCpp 0.4.0 — Release QA Build and FPS Test Project](gameplay/FPS_DIST_QA_BUILD_2026-11-14.md)
- [NorthStarCpp 0.4.0 — FPS QA acceptance (2026-11-14)](gameplay/FPS_RELEASE_QA_2026-11-14.md)
- [NorthStarCpp: Gameplay Framework Phase 2 — 2026-11-18](gameplay/GAMEPLAY_FRAMEWORK_RUNTIME_PHASE2_2026-11-18.md)
- [NorthStarCpp Gameplay Framework — Phase 3 implementation & QA](gameplay/GAMEPLAY_FRAMEWORK_RUNTIME_PHASE3_2026-11-18.md)
- [NorthStarCpp Gameplay Framework — UE5.3 architectural alignment](gameplay/GAMEPLAY_FRAMEWORK_UE53_ALIGNMENT_2026-11-18.md)
- [First Person Platform — pistol/arms ADS visibility (2026-11-19)](gameplay/PISTOL_ADS_VIEWMODEL_VISIBILITY_2026-11-19.md)
- [Pistol aiming / real muzzle convergence — 2026-11-17](gameplay/PISTOL_AIM_MUZZLE_CONVERGENCE_2026-11-17.md)
- [NorthStar Player / Character decomposition — initial authoring slice (2026-11-15)](gameplay/PLAYER_CHARACTER_DECOMPOSITION_2026-11-15.md)
- [NorthStar Player Entity Composition — 2026-11-16](gameplay/PLAYER_ENTITY_COMPOSITION_2026-11-16.md)
- [Input Focus / WASD Regression — NorthStarCpp](gameplay/PLAYER_VIEWPORT_KEYBOARD_FOCUS_QA_2026-11-18.md)
- [Mini-14 Prefab Preview — 2026-11-16](gameplay/PREFAB_MINI14_PREVIEW_FIX_2026-11-16.md)
- [Engine-owned WeaponBallistics — 2026-11-17](gameplay/ROOT_WEAPON_BALLISTICS_2026-11-17.md)
- [Project Save Games — engine.save](gameplay/SAVE_GAME.md)
- [NorthStarCpp — Shared weapon and casing prefabs](gameplay/SHARED_WEAPON_PREFABS_2026-11-17.md)
- [NorthStarCpp — One physical pistol prefab, two runtime states](gameplay/SINGLE_PISTOL_PREFAB_EQUIP_QA_2026-11-18.md)

### Historical Archive (2)

- [NorthStarCpp — Historic Scene V2 Quick Start (Archived)](history/START_HERE_SCENE_V2_ARCHIVE_2026-11-18.md)
- [NorthStar C++ — Vehicle subsystem / Jolt integration](history/VEHICLE_SYSTEM_2026-11-15_SNAPSHOT.md)

### Materials / Shaders (25)

- [NorthStarCpp Qt Editor — Material assignment and authoring](materials/EDITOR_MATERIAL_ASSIGNMENT_2026-11-14.md)
- [NorthStarCpp Qt Editor: native geometry and material repair](materials/EDITOR_NATIVE_MESH_MATERIAL_REPAIR_2026-11-15.md)
- [NorthStarCpp 2026 — Real GPU Materials, UV and PBR Integration](materials/GPU_PBR_MATERIAL_INTEGRATION_2026-11-14.md)
- [NorthStarCpp — Hardware per-material draw timestamps](materials/MATERIAL_BATCH_GPU_TIMING_2026-11-22.md)
- [NorthStar Material Editor — UE 5.3.2 comparison, 2026-11-23](materials/MATERIAL_EDITOR_UE53_PARITY_2026_11_23.md)
- [NorthStar Material Editor — Unreal Engine 5.3.2 functional reference](materials/MATERIAL_EDITOR_UE53_REFERENCE_2026-11-22.md)
- [NorthStar Material Editor — unified visual workflow (2026-11-16)](materials/MATERIAL_EDITOR_VISUAL_WORKSPACE_2026-11-16.md)
- [NorthStarCpp — Material Functions, asynchronous shader variants and persistent PSO cache](materials/MATERIAL_FUNCTIONS_ASYNC_SHADER_PSO_CACHE_QA_2026-11-15.md)
- [NorthStar Material Graph / GPU parity, P1 increment — 2026-11-22](materials/MATERIAL_GRAPH_GPU_PARITY_2026-11-22.md)
- [NorthStar Material Graph / GPU Preview P0 increment](materials/MATERIAL_GRAPH_GPU_PIPELINE_P0_2026-11-22.md)
- [NorthStarCpp Material Graph — Optimization and GPU Profiling](materials/MATERIAL_GRAPH_OPTIMIZATION_GPU_QA_2026-11-22.md)
- [NorthStarCpp — Material Graph SSA/CSE compiler](materials/MATERIAL_GRAPH_SSA_CSE_2026-11-22.md)
- [NorthStarCpp — typed Material Graph and character asset namespace](materials/MATERIAL_GRAPH_TYPED_CHARACTER_NAMESPACE_QA_2026-11-15.md)
- [MT28 native YMAT identity restoration — QA record](materials/MT28_YMAT_IDENTITY_RESTORATION_2026-11-18.md)
- [NorthStarCpp Native GPU Multilayer Materials — 2026-11-21](materials/NATIVE_GPU_MULTILAYER_2026-11-21.md)
- [Physics Material ID — Jolt per-triangle surfaces (2026-11-15)](materials/PHYSICS_SURFACE_MATERIALS_JOLT_2026-11-15.md)
- [NorthStarCpp Qt Editor — Material Sphere Picker](materials/QT_EDITOR_MATERIAL_SPHERE_PICKER_2026-11-14.md)
- [NorthStarCpp Material Editor 3.0 — implementation and QA](materials/QT_MATERIAL_EDITOR_3_2026-11-15.md)
- [NorthStarCpp Material Editor 3.0 — P0 Acceptance and Preview Studio Key Light](materials/QT_MATERIAL_EDITOR_P0_QA_PREVIEW_LIGHT_2026-11-15.md)
- [NorthStarCpp Qt Material Graph Editor — first authoring milestone](materials/QT_MATERIAL_GRAPH_EDITOR_2026-11-14.md)
- [NorthStarCpp — Material Graph 2.0 and native GPU Material Preview](materials/QT_MATERIAL_GRAPH_V2_GPU_PREVIEW_2026-11-15.md)
- [RED4 MultilayerMask import adapter (2026-11-21)](materials/RED4_MASKLIST_INTEROP_2026-11-21.md)
- [NorthStarCpp — P0 Async GPU Object Picking & Material Graph Editor](materials/UE532_EDITOR_ASYNC_GPU_PICK_MATERIAL_GRAPH_2026-11-16.md)
- [NorthStarCpp — YMAT kind 30 loading and Win32 error dialog stabilization](materials/YMAT_KIND30_AND_DIALOG_STORM_FIX_2026-11-14.md)
- [NorthStarCpp — Editable Native YMAT Libraries QA](materials/YMAT_MULTI_ENTRY_EDITABLE_MATERIAL_EDITOR_QA_2026-11-15.md)

### Physics / Collisions (15)

- [NorthStarCpp — Character self-collision, Abby grip and weapon attachment](physics/ABBY_SELF_COLLISION_GRIP_2026-11-17.md)
- [Camera-versus-player collision regression — 2026-11-18](physics/CAMERA_OWNER_COLLISION_2026-11-18.md)
- [Abby / WeaponLab — collision-aware clavicle IK acceptance](physics/CLAVICLE_COLLISION_AWARE_IK_2026-11-17.md)
- [NorthStarCpp — UE-style advanced collision authoring](physics/EDITOR_COLLISION_UE_STYLE_ADVANCED_2026-11-15.md)
- [NorthStarCpp — V-HACD Auto Convex и Collision Response Matrix](physics/EDITOR_COLLISION_VHACD_RESPONSE_MATRIX_2026-11-15.md)
- [NorthStarCpp — Collider Authoring and Wireframe (2026-11-15)](physics/EDITOR_COLLISION_WIREFRAME_PREFABS_2026-11-15.md)
- [Endorphin geometry and balance](physics/ENDORPHIN_GEOMETRY_BALANCE.md)
- [Endorphin physical step execution (experimental)](physics/ENDORPHIN_PHYSICAL_STEP.md)
- [Endorphin indexed rig profile v1](physics/ENDORPHIN_RIG_PROFILE_V1.md)
- [Endorphin solved contacts and load-aware coordination](physics/ENDORPHIN_SOLVED_CONTACTS.md)
- [Endorphin whole-body coordination](physics/ENDORPHIN_WHOLE_BODY_COORDINATION.md)
- [Jolt Physics — NorthStarCpp](physics/JOLT_PHYSICS.md)
- [KaylaNightCity native Jolt first-frame crash fix — NorthStarCpp 0.6.1](physics/KAYLANIGHTCITY_JOLT_TEMP_ALLOCATOR_CRASH_FIX_0_6_1_2026-11-16.md)
- [NorthStarCpp 0.6.2 — PhysicsScene streaming / allocation optimization](physics/PHYSICS_RESIDENCY_RUNTIME_OPTIMIZATION_2026-11-17.md)
- [Player Motor — Stop Before Direction Change](physics/PLAYER_STOP_BEFORE_DIRECTION_CHANGE_2026-11-22.md)

### Release / QA / Documentation (21)

- [NorthStarCpp — Application Branding and Resource Ownership](release/BRANDING.md)
- [NorthStarCpp — Thematic Documentation Layout Migration](release/DOC_STRUCTURE_MIGRATION_2026-11-19.md)
- [NorthStarCpp — Documentation Consolidation Audit](release/DOCS_CONSOLIDATION_2026-11-18.md)
- [NorthStarCpp — Documentation Consolidation (2026-11-19)](release/DOCUMENTATION_REGISTRY_AND_DEDUP_2026-11-19.md)
- [NorthStarCpp 0.7.0 — separate Engine and Game Client distributions](release/ENGINE_CLIENT_SPLIT_0_7_0.md)
- [NorthStarCpp — functional engine migration ledger](release/ENGINE_MIGRATION_STATUS.md)
- [NorthStarCpp 2026 — Engine API/ABI provider synchronization](release/ENGINE_PROVIDER_SYNC_2026-11-14.md)
- [NorthStarCpp — Unified Console Log Presentation](release/ENGINE_UNIFIED_COLORED_CONSOLE_LOGS_2026-11-19.md)
- [NorthStarCpp — active foundation migration (2026-11-16)](release/FOUNDATION_MODERN_PATH_MIGRATION_2026-11-16.md)
- [Foundation compiler warning cleanup — 2026-11-14](release/FOUNDATION_WARNING_CLEANUP_2026-11-14.md)
- [NorthStarCpp — full-scale game-engine readiness audit](release/FULL_ENGINE_READINESS_AUDIT_2026-11-14.md)
- [NorthStarCpp — Standalone Game Distribution](release/GAME_DISTRIBUTION.md)
- [NorthStarCpp — GNU GCC Development Shell](release/GCC_DEVELOPMENT_SHELL.md)
- [NorthStarCpp 0.6.0 — Windows Release build / QA status](release/NORTHSTARCPP_0_6_0_BUILD_QA_2026-11-16.md)
- [NorthStarCpp 0.6.2 — Windows x64 Release and QA](release/NORTHSTARCPP_0_6_2_BUILD_QA_2026-11-16.md)
- [NorthStarCpp 0.7.1 — Change log](release/RELEASE_NOTES_0.7.1.md)
- [NorthStarCpp — Serious Engine 1.10 capability comparison](release/SERIOUS_ENGINE_PARITY_2026-11-14.md)
- [NorthStarCpp — единая структура исходников и результатов сборки](release/SINGLE_BUILD_LAYOUT_2026-11-17.md)
- [NorthStarCpp — UE 5.3.2 architecture reference & performance audit](release/UE532_ARCHITECTURE_PERFORMANCE_AUDIT_2026-11-16.md)
- [NorthStarCpp — UE 5.3.2 architecture and performance audit](release/UE532_NORTHSTAR_PERFORMANCE_STABILITY_2026-11-17.md)
- [Windows FileInfo / VERSIONINFO for NorthStar Binaries](release/WINDOWS_FILEINFO_ALL_BINARIES_2026-11-15.md)

### Render (7)

- [NorthStarCpp renderer: built-in shader and C++ system refactor](render/BUILTIN_SHADERS_REFACTOR_2026-11-21.md)
- [NorthStarCpp — CSM, engine.sky, GPU picking, Vulkan command lifetime](render/CSM_SKY_PICK_LIFECYCLE_QA_2026-11-21.md)
- [NorthStarCpp — Native PCSS Soft Shadows (Vulkan + D3D12)](render/PCSS_SHADOWS_VULKAN_D3D12_2026-11-21.md)
- [NorthStarCpp — renderer(10).zip reference and GPU acceptance](render/RENDERER10_GBUFFER_HIZ_REFERENCE_AUDIT_2026-11-21.md)
- [Renderer(8) reference audit and NorthStarCpp rendering iteration](render/RENDERER8_GBUFFER_PCSS_OPTIMIZATION_2026-11-21.md)
- [Vulkan Landscape shadows — implementation and QA (2026-11-20)](render/VULKAN_LANDSCAPE_SHADOWS_2026-11-20.md)
- [Vulkan GPU Sky Material Graph — undeclared gpu_sky fix](render/VULKAN_SKY_MATERIAL_GLSL_FIX_2026-11-21.md)

### Rendering / GPU (43)

- [NorthStar Cinematic Sequencer + Native GPU Acceptance](rendering/CINEMATIC_SEQUENCER_GPU_QA_2026-11-16.md)
- [Cyberpunk D3D12 hot-path — 2026-11-21](rendering/CYBERPUNK_D3D12_HOTPATH_2026-11-21.md)
- [NorthStarCpp — Cyberpunk performance QA (2026-11-21)](rendering/CYBERPUNK_FPS_HOTPATH_2026-11-21.md)
- [NorthStarCpp — Cyberpunk scene streaming and renderer load profiling](rendering/CYBERPUNK_SCENE_STREAMING_PERFORMANCE_2026-11-21.md)
- [NorthStarCpp Renderer — D3D11/D3D12 Monolith Decomposition](rendering/D3D11_D3D12_RENDERER_DECOMPOSITION_2026-11-15.md)
- [Direct3D 12 native provider — integration and verification](rendering/D3D12_RENDER_PROVIDER_2026-11-14.md)
- [NorthStarCpp Qt Editor — Engine GPU Viewport and ECS Component Inspector](rendering/EDITOR_GPU_VIEWPORT_ECS_COMPONENTS_2026-11-14.md)
- [NorthStarCpp — root Engine Render shader API](rendering/ENGINE_RENDER_SHADER_API_2026-11-18.md)
- [NorthStarCpp — CPU Frame Timeline, V8 Event Bridge, and Runtime Integration](rendering/FRAME_PIPELINE_PROFILING_AND_V8_BRIDGE_2026-11-14.md)
- [NorthStarCpp — FrameQoS + StreamBudgeter + VisibilityPass (P0, Phase 1)](rendering/FRAME_QOS_STREAM_BUDGET_VISIBILITY_P0_2026-11-19.md)
- [NorthStarCpp: Real GPU Provider Device Validation](rendering/NORTHSTAR_GPU_PROVIDER_RUNTIME_PROBE_2026-11-15.md)
- [NorthStarCpp — Project Browser renderer compatibility and official build](rendering/NORTHSTAR_PROJECT_BROWSER_RENDER_CAPABILITIES_QA_2026-11-15.md)
- [NorthStarCpp — Runtime decomposition, Pistol collider and Release QA gate](rendering/NORTHSTAR_RELEASE_GATE_FRAME_AND_GPU_2026-11-17.md)
- [NorthStarCpp — GPU Render Graph Transient Aliasing & Cross-API Synchronization](rendering/NORTHSTAR_RENDER_GRAPH_ALIASING_SYNC2_2026-11-15.md)
- [NorthStarCpp — Render Graph N-Resource Aliasing, Declarative PostFX, Vulkan Sync2 and GPU Profiling](rendering/NORTHSTAR_RENDER_GRAPH_N_RESOURCE_POSTFX_2026-11-15.md)
- [NorthStarCpp — GPU Render Graph Resource Management](rendering/NORTHSTAR_RENDER_GRAPH_RESOURCES_2026-11-15.md)
- [NorthStarCpp — Vulkan GPU Provider First Runtime Milestone](rendering/NORTHSTAR_VULKAN_GPU_PROVIDER_2026-11-15.md)
- [Qt Editor DPI / large-document acceptance and Material Function GPU QA](rendering/QT_CODE_EDITOR_DPI_GPU_QA_2026-11-16.md)
- [NorthStarCpp Renderer Provider Parity — Phase 1](rendering/RENDER_PROVIDER_PARITY_PHASE_2026-11-15.md)
- [NorthStarCpp — D3D12/Vulkan HDR Visual Parity & Multi-layer Transparency](rendering/RENDERER_D3D12_VULKAN_VISUAL_PARITY_TRANSPARENCY_2026-11-17.md)
- [NorthStarCpp — GBuffer parity and temporal-motion foundation](rendering/RENDERER_GBUFFER_PARITY_TEMPORAL_MOTION_FOUNDATION_2026-11-17.md)
- [NorthStarCpp — Renderer parity audit and optimization iteration](rendering/RENDERER_GBUFFER_POSTFX_PARITY_2026-11-16.md)
- [NorthStarCpp — эталонный renderer(7).zip: аудит и план паритета](rendering/RENDERER_REFERENCE_AUDIT_AND_GPU_PARITY_2026-11-17.md)
- [NorthStarCpp — reference renderer migration (2026-11-16)](rendering/RENDERER_REFERENCE_MIGRATION_2026-11-16.md)
- [NorthStarCpp — Vulkan Sun Lighting, Contact Shadows and Film-Grain Optimization](rendering/RENDERER_SUN_CONTACT_SHADOW_POSTFX_2026-11-17.md)
- [NorthStarCpp Vulkan: Auto Exposure, Bloom Quality, HDR Forward World, Provider QA](rendering/RENDERER_VULKAN_AUTO_EXPOSURE_BLOOM_FORWARD_PARITY_2026-11-17.md)
- [NorthStarCpp — Vulkan CSM + persistent Pipeline Cache](rendering/RENDERER_VULKAN_CSM_PIPELINE_CACHE_2026-11-17.md)
- [NorthStarCpp — Vulkan Half-Resolution SSAO and Bilateral Resolve](rendering/RENDERER_VULKAN_HALFRES_SSAO_2026-11-17.md)
- [NorthStarCpp — Vulkan HDR/PostFX Compositor](rendering/RENDERER_VULKAN_HDR_POSTFX_COMPOSITOR_2026-11-17.md)
- [Sea of Rust — Native YDR/YTD Corruption Fix (Historical Reference)](rendering/RUSTSEA_NATIVE_RENDER_FIX_2026-11-17.md)
- [NorthStarCpp — Scene System Parity, Phase 2](rendering/SCENE_PARITY_PHASE2_GPU_HLOD_PORTALS_OUTLINER_PROFILER_2026-11-17.md)
- [Scene System — Phase 3: D3D12 eviction, real HLOD rendering, authored portal polygons, profiling](rendering/SCENE_PARITY_PHASE3_D3D12_HLOD_POLYGONS_PROFILE_2026-11-17.md)
- [Shader Hot Reload v2: GPU acceptance (2026-11-16)](rendering/SHADER_HOT_RELOAD_V2_2026-11-16.md)
- [NorthStarCpp — Vulkan Shader Hot Reload (ABI v1)](rendering/SHADER_HOT_RELOAD_VULKAN_2026-11-16.md)
- [NorthStarCpp Editor P0 — ECS DLL Lifecycle & GPU ID Picking](rendering/UE532_EDITOR_GPU_ID_DLL_LIFECYCLE_2026-11-15.md)
- [NorthStarCpp Editor — GPU object-ID picking, Vulkan and D3D12](rendering/UE532_EDITOR_GPU_ID_VULKAN_D3D12_2026-11-16.md)
- [NorthStarCpp GPU Picking v2 — ECS Entity IDs, Vulkan/D3D12](rendering/UE532_EDITOR_GPU_PICKING_ENTITY_ABI_V2_2026-11-16.md)
- [NorthStarCpp Qt Editor — P0 Details / GPU hardware continuation](rendering/UE532_EDITOR_P0_DETAILS_GPU_ITERATION_2026-11-15.md)
- [NorthStarCpp — independently compiled Viewport::draw](rendering/VIEWPORT_DRAW_SEPARATE_TU_2026-11-17.md)
- [Vulkan material near-plane clipping regression — 2026-11-21](rendering/VULKAN_MATERIAL_NEAR_PLANE_CLIPPING_FIX_2026-11-21.md)
- [NorthStarCpp — Win32/Viewport decomposition and native CPU/GPU profile](rendering/WINDOW_VIEWPORT_DECOMPOSITION_GPU_PROFILE_2026-11-17.md)
- [NorthStarCpp D3D12 — CSM/PSSM and HDR Postprocessing Acceptance](rendering/ZF_RENDERER_CSM_HDR_2026-11-15.md)
- [NorthStarCpp Renderer — ZF/RAGE Renderer Migration](rendering/ZF_RENDERER_TRANSFER_2026-11-14.md)

### Scene (2)

- [NorthStarCpp Scene / reference streaming architecture review](scene/REFERENCE_SCENE_STREAMING_REVIEW_2026-11-20.md)
- [NorthStarCpp WorldPartition — multi-file scene storage v1](scene/WORLD_SECTOR_STORAGE_2026-11-20.md)

### Scripting / API (47)

- [NorthStarCpp — Editor JavaScript API P0, Stage 14](scripting/EDITOR_API_P0_CONTROLLER_AND_PREFABS_STAGE14_2026-11-19.md)
- [NorthStarCpp Editor API — P0 Extension Service and structural commands (Stage 13)](scripting/EDITOR_API_P0_EXTENSION_SERVICE_OUTLINER_STAGE13_2026-11-19.md)
- [NorthStarCpp — Editor API Stage 15: Extension TU Split, Scene P0 Audit, Typed Asset Editing](scripting/EDITOR_API_STAGE15_EXTENSION_SPLIT_TYPED_ASSET_EDIT_2026-11-19.md)
- [NorthStarCpp — Stage 16: Composite Scene Commands, Asset Transactions, Player Mod Host](scripting/EDITOR_API_STAGE16_COMPOSITE_SCENE_ASSETS_PLAYER_MOD_HOST_2026-11-19.md)
- [NorthStarCpp Stage 17 — Editor Transactions, Player Mods, Clean Builds, GPU QA](scripting/EDITOR_API_STAGE17_CLEAN_QA_PLAYER_MODS_GPU_2026-11-19.md)
- [NorthStarCpp — Editor Engine API Stage 9](scripting/EDITOR_ENGINE_API_COMMAND_TRANSACTIONS_STAGE9_2026-11-19.md)
- [NorthStarCpp Editor Engine API — Stage 7 (commands / materials / runtime)](scripting/EDITOR_ENGINE_API_COMMANDS_RUNTIME_STAGE7_2026-11-19.md)
- [NorthStarCpp — Editor Commands / Component Field Transactions (Stage 8)](scripting/EDITOR_ENGINE_API_COMPONENT_FIELD_TRANSACTIONS_STAGE8_2026-11-19.md)
- [NorthStarCpp — Engine API scene queries and asset metadata (Stage 6)](scripting/EDITOR_ENGINE_API_SCENE_QUERY_ASSET_METADATA_STAGE6_2026-11-19.md)
- [NorthStarCpp — Editor JavaScript Extension Host, Stage 11](scripting/EDITOR_JAVASCRIPT_EXTENSION_HOST_STAGE11_2026-11-19.md)
- [NorthStarCpp — Editor JavaScript API / Modding Foundation (Stage 10)](scripting/EDITOR_JAVASCRIPT_MOD_API_STAGE10_2026-11-19.md)
- [NorthStarCpp — Editor JS visibility transactions and extension hardening (Stage 12)](scripting/EDITOR_JS_VISIBILITY_AND_EXTENSION_HARDENING_STAGE12_2026-11-19.md)
- [NorthStarCpp — Editor / V8 API startup recovery](scripting/EDITOR_SCRIPT_API_STARTUP_RECOVERY_2026-11-19.md)
- [NorthStarCpp: Editor ScriptRuntime + Script Console — Stage 4](scripting/EDITOR_SCRIPT_RUNTIME_CONSOLE_2026-11-18.md)
- [NorthStarCpp — Unified Editor API / Script-First Migration, Stage 5](scripting/EDITOR_UNIFIED_SCRIPT_API_MIGRATION_STAGE5_2026-11-18.md)
- [NorthStarCpp — compiled, read-only engine API script resources](scripting/EMBEDDED_ENGINE_SCRIPT_API_2026-11-16.md)
- [Embedded NorthStarCpp Script API — usability pass](scripting/EMBEDDED_SCRIPT_API_USABILITY_2026-11-16.md)
- [NorthStarCpp — Unified Engine API / Stage 2](scripting/ENGINE_API_EDITOR_HOST_REFLECTION_STAGE2_2026-11-18.md)
- [NorthStarCpp — Unified Engine API / Editor Migration](scripting/ENGINE_API_EDITOR_MIGRATION_2026-11-18.md)
- [NorthStarCpp — Engine API hierarchy and implementation boundaries](scripting/ENGINE_API_HIERARCHY_2026-11-18.md)
- [NorthStarCpp — Unified Engine API / Stage 3](scripting/ENGINE_API_PROVIDER_LIFECYCLE_V8_BRIDGE_STAGE3_2026-11-18.md)
- [NorthStarCpp — unified engine API and modularity audit](scripting/ENGINE_API_UNIFICATION_MODULARITY_2026-11-17.md)
- [NorthStarCpp — Engine Editor / API / Script Diagnostics](scripting/ENGINE_EDITOR_SCRIPT_DIAGNOSTICS_2026-11-18.md)
- [KaylaNightCity — игровые скрипты и границы ответственности](scripting/KAYLANIGHTCITY_SCRIPT_ARCHITECTURE.md)
- [NorthStarCpp — TypeScript SDK, модульный bootstrap и IntelliSense](scripting/NORTHSTAR_SDK_TYPESCRIPT_MODULES_EDITOR_2026-11-17.md)
- [Исправление запуска Player: Assets.weaponAnimations](scripting/PLAYER_WEAPON_ANIMATIONS_BOOT_FIX_2026-11-19.md)
- [NorthStarCpp: project scripts as first-class assets](scripting/PROJECT_SCRIPT_ASSETS_MIGRATION_2026-11-17.md)
- [NorthStarCpp: active project script migration](scripting/PROJECT_SCRIPT_SDK_MIGRATION_2026-11-17.md)
- [NorthStarCpp — стиль игровых JavaScript-скриптов](scripting/PROJECT_SCRIPT_STYLE_GUIDE.md)
- [NorthStarCpp project scripting: ECS, scene components, hot reload, distribution](scripting/PROJECT_SCRIPTING_BRIDGE.md)
- [Script API bootstrap: modularization, observability and bounded work](scripting/SCRIPT_API_BOOTSTRAP_REFACTOR_2026-11-16.md)
- [Script-first gameplay migration — NorthStarCpp](scripting/SCRIPT_FIRST_GAMEPLAY_MIGRATION.md)
- [NorthStarCpp scripting release acceptance — 2026-11-14](scripting/SCRIPTING_RELEASE_ACCEPTANCE_2026-11-14.md)
- [engine.scripting — Integrated Player and V8 Verification](scripting/SCRIPTING_VERIFICATION_2026-11-14.md)
- [NorthStarCpp — Scriptable World API Roadmap](scripting/SCRIPTING_WORLD_AUTHORING_ROADMAP_2026-11-14.md)
- [NorthStarCpp — shared script root OOP refactor](scripting/SHARED_ROOT_SCRIPTS_OOP_REFACTOR_2026-11-16.md)
- [NorthStarCpp: V8 15.8 and clean Windows release gates](scripting/V8_15_8_CLEAN_VM_RELEASE_GATES_2026-11-14.md)
- [NorthStarCpp - V8 15.8 native Windows SDK build](scripting/V8_15_8_NATIVE_SDK_BUILD_2026-11-14.md)
- [V8 15.8.62 — Overlapped IPC, worker pool and frame profiling](scripting/V8_ASYNC_IPC_POOL_FRAME_PROFILING_2026-11-14.md)
- [Native V8 Provider — UCRT64 Build and Verification](scripting/V8_PROVIDER_UCRT64.md)
- [NorthStarCpp — Qt/V8 process isolation and stable V8 source lock](scripting/V8_QT_PROCESS_ISOLATION_2026-11-14.md)
- [NorthStarCpp — V8 release acceptance audit](scripting/V8_RELEASE_ACCEPTANCE_2026-11-14.md)
- [V8 15.8.62 Developer Sidecar — Refactoring and Performance](scripting/V8_SIDECAR_OPTIMIZATION_2026-11-14.md)
- [NorthStarCpp - V8 SDK vendor download](scripting/V8_VENDOR_SDK_DOWNLOAD_2026-11-14.md)
- [NorthStarCpp — compiled ScriptRuntime binding units](scripting/WINDOW_SCRIPT_BINDINGS_TU_2026-11-17.md)
- [NorthStarCpp — типизированные домены ScriptRuntime](scripting/WINDOW_SCRIPT_DOMAIN_INTERFACES_2026-11-17.md)
- [NorthStarCpp — Scene / ECS / Camera capability refactor](scripting/WINDOW_SCRIPT_SCENE_ECS_CAMERA_CAPABILITIES_2026-11-17.md)

### UI / HUD (11)

- [CEF final GPU capture + timestamp acceptance — 2026-11-20](ui/CEF_GPU_CAPTURE_TIMESTAMPS_QA_2026-11-20.md)
- [CEF HTML/CSS integration — 2026-11-20](ui/CEF_HTML_CSS_INTEGRATION_2026-11-20.md)
- [NorthStarCpp — CEF Player/Qt World Outliner integration (2026-11-20)](ui/CEF_PLAYER_OUTLINER_INTEGRATION_2026-11-20.md)
- [CEF GPU Player / embedded PIE input QA — 2026-11-20](ui/CEF_PLAYER_PIE_INPUT_QA_2026-11-20.md)
- [NorthStarCpp CEF 150 — development integration / production gap](ui/CEF_PROVIDER_ACCEPTANCE_2026-11-20.md)
- [NorthStarCpp — Qt Icon and UI Resources in NSP](ui/NSP_UI_RESOURCES.md)
- [NorthStarCpp — .nui convergence: legacy FPS, hot reload and canvas](ui/NUI_CONVERGENCE_FPS_HOTRELOAD_CANVAS_2026-11-17.md)
- [NorthStar UI XML v3 — format and implementation](ui/NUI_XML_V3_SPEC_2026-11-17.md)
- [Qt development shell / CEF game UI — 2026-11-20](ui/QT_DEV_SHELL_CEF_GAME_UI_INPUTS_2026-11-20.md)
- [NorthStarCpp — project-owned UI assets, schema v2 and authoring editor](ui/UI_ASSET_PIPELINE_V2_2026-11-17.md)
- [NorthStarCpp: UI Document assets (.nui)](ui/UI_DOCUMENT_ASSETS_2026-11-17.md)

### Vehicles / Traffic (12)

- [The Rust Sea / Bastion — Visual Rework v2 (Historical Reference)](vehicles/BASTION_VISUAL_REWORK_V2_2026-11-17.md)
- [NorthStarCpp 0.5.0 — engine.vehicle/native project-open fix](vehicles/ENGINE_VEHICLE_PROVIDER_PROJECT_OPEN_2026-11-16.md)
- [MT28 — asynchronous full-detail preload and GPU instancing roadmap](vehicles/MT28_ASYNC_PRELOAD_GPU_INSTANCING_2026-11-17.md)
- [MT28 — подтверждённый дефект нижней непрозрачной панели](vehicles/MT28_UNDERBODY_PANEL_FIX_2026-11-17.md)
- [NorthStar Vehicle Assets — Scout 01](vehicles/NVEHICLE_SCOUT_01.md)
- [NorthStarCpp — sharedAssets / GTA Traffic Signal Prefabs](vehicles/SHARED_TRAFFIC_SIGNAL_PREFABS_2026-11-19.md)
- [NorthStarCpp — Vehicle AI / Damage / Occupants](vehicles/VEHICLE_AI_DAMAGE_OCCUPANTS_FOUNDATION_2026-11-18.md)
- [NorthStarCpp — Vehicle Domain Review](vehicles/VEHICLE_DOMAIN_REVIEW_2026-11-17.md)
- [NorthStarCpp Vehicle Physical Occupants — 2026-11-19](vehicles/VEHICLE_PHYSICAL_OCCUPANTS_2026-11-19.md)
- [NorthStarCpp — Vehicles reference audit / engine.vehicle handling v4](vehicles/VEHICLE_REFERENCE_AUDIT_HANDLING_V4_2026-11-18.md)
- [NorthStarCpp — Vehicle FPS and MT28 rendering optimization](vehicles/VEHICLE_RENDER_PERFORMANCE_2026-11-17.md)
- [NorthStarCpp — Vehicle Traffic, Damage, Occupants and Frame QA](vehicles/VEHICLE_TRAFFIC_DAMAGE_FRAMES_QA_2026-11-19.md)

### VFX / Particles (4)

- [NorthStarCpp — Engine.VFX / GPU Compute / FP Weapon Migration](vfx/VFX_GPU_COMPUTE_FP_WEAPON_MIGRATION_2026-11-19.md)
- [NorthStarCpp — VFX Phase 4: muzzle lighting, physical surfaces, decal projection](vfx/VFX_PHASE4_LIGHTS_SURFACES_DECALS_2026-11-18.md)
- [NorthStarCpp — VFX reference audit / weapon particles (2026-11-18)](vfx/VFX_WEAPON_REFERENCE_PARITY_2026-11-18.md)
- [NorthStarCpp Weather VFX — 2026-11-19](vfx/WEATHER_VFX_VFX3_REFERENCE_2026-11-19.md)

### World / Scenes (10)

- [NorthStarCpp — NEF8 Scene V2 Binary Compatibility](world/BINARY_SCENES.md)
- [NorthStar Landscape Brush Parity (UE 5.3.2, 2026-11-20)](world/LANDSCAPE_BRUSH_PARITY_UE532_2026-11-20.md)
- [NorthStar — Landscape Entity workflow (implementation checkpoint)](world/LANDSCAPE_ENTITY_WORKFLOW_2026-11-20.md)
- [NorthStar Sculpt: no height changes — root-cause fix (2026-11-20)](world/LANDSCAPE_SCULPT_FIX_2026-11-20.md)
- [NorthStar Landscape Mode — UE 5.3.2 parity ledger](world/LANDSCAPE_UE53_MANAGE_PARITY_2026-11-20.md)
- [NorthStarCpp — physical world pickups and hover prompts (2026-11-18)](world/PHYSICAL_WORLD_PICKUPS_2026-11-18.md)
- [NorthStarCpp: typed scene lights (Point, Spot, Directional, Sky)](world/SCENE_LIGHT_ACTORS_2026-11-17.md)
- [Scene architecture and persistence: targeted optimization — 2026-11-17](world/SCENE_REFERENCE_COMPACT_INDEX_IDEMPOTENT_SAVE_2026-11-17.md)
- [NorthStar Terrain & Landscape Authoring — 2026-11-20](world/TERRAIN_LANDSCAPE_AUTHORING_2026-11-20.md)
- [Unreal Engine 5.3.2 Landscape source review → NorthStar Landscape design](world/UE532_LANDSCAPE_SOURCE_REVIEW_2026-11-20.md)

### Other reference (7)

- [NorthStar Material Editor — async GPU readback and 256-node QA](MATERIAL_EDITOR_ASYNC_READBACK_STRESS_2026-11-23.md)
- [NorthStar Material Editor: GPU Node Preview Scheduler](MATERIAL_EDITOR_GPU_NODE_SCHEDULER_2026-11-23.md)
- [NorthStar Material Editor vs Unreal Engine 5.3.2](MATERIAL_EDITOR_UE53_PARITY_2026-11-22.md)
- [NorthStar Material Editor — follow-up on UE 5.3.2 parity](MATERIAL_EDITOR_UE53_PROGRESS_2026-11-23.md)
- [NorthStar Pack (.nsp)](NORTHSTAR_PAK.md)
- [Проверка ориентации оружия, muzzle и ADS (23.11.2026)](WEAPON_PRESENTATION_BASIS_2026-11-23.md)
- [Weather wind GPU integration (NorthStar 0.8 alpha)](weather_wind_gpu_integration.md)

## Project, engine and tool documentation (38)

These retain their own ownership; their contents are not reproduced here.

### Projects (18)

- [Projects/AbbyPistolDemo/docs/FPS_VIEWMODEL_ACCEPTANCE_2026-11-16.md](../../Projects/AbbyPistolDemo/docs/FPS_VIEWMODEL_ACCEPTANCE_2026-11-16.md)
- [Projects/AbbyPistolDemo/README.md](../../Projects/AbbyPistolDemo/README.md)
- [Projects/ActionRPG_NorthStar/migration/README.md](../../Projects/ActionRPG_NorthStar/migration/README.md)
- [Projects/ActionRPG_NorthStar/migration/ue58_workcopy/README.md](../../Projects/ActionRPG_NorthStar/migration/ue58_workcopy/README.md)
- [Projects/ActionRPG_NorthStar/README.md](../../Projects/ActionRPG_NorthStar/README.md)
- [Projects/ActionRPG_UE5-main/README.md](../../Projects/ActionRPG_UE5-main/README.md)
- [Projects/CityPedestrianLab/README.md](../../Projects/CityPedestrianLab/README.md)
- [Projects/CyberpunkRendererBenchmark/README.md](../../Projects/CyberpunkRendererBenchmark/README.md)
- [Projects/JacksonReconstruction/README.md](../../Projects/JacksonReconstruction/README.md)
- [Projects/NPCTrainingYard/README.md](../../Projects/NPCTrainingYard/README.md)
- [Projects/SeaOfDunes/backups/pre_player_20261124_093201/README.md](../../Projects/SeaOfDunes/backups/pre_player_20261124_093201/README.md)
- [Projects/SeaOfDunes/backups/pre_v2_20261124_090520/README.md](../../Projects/SeaOfDunes/backups/pre_v2_20261124_090520/README.md)
- [Projects/SeaOfDunes/README.md](../../Projects/SeaOfDunes/README.md)
- [Projects/VehicleSystemsTest/docs/LIVING_ROADS_PHASE1_2026-11-22.md](../../Projects/VehicleSystemsTest/docs/LIVING_ROADS_PHASE1_2026-11-22.md)
- [Projects/VehicleSystemsTest/docs/ORIGINAL_TRAFFIC_SIGNALS_2026-11-19.md](../../Projects/VehicleSystemsTest/docs/ORIGINAL_TRAFFIC_SIGNALS_2026-11-19.md)
- [Projects/VehicleSystemsTest/README.md](../../Projects/VehicleSystemsTest/README.md)
- [Projects/WindFoliageLab/README.md](../../Projects/WindFoliageLab/README.md)
- [Projects/WindFoliageLab/SURFACE_TEXTURES.md](../../Projects/WindFoliageLab/SURFACE_TEXTURES.md)

### engine (15)

- [engine/northstarcpp/builtInShaders/README.md](../engine/northstarcpp/builtInShaders/README.md)
- [engine/northstarcpp/docs/audio/REAL_THUNDER_PROPAGATION_2026-11-23.md](../engine/northstarcpp/docs/audio/REAL_THUNDER_PROPAGATION_2026-11-23.md)
- [engine/northstarcpp/docs/VFX_REFERENCE_PARITY.md](../engine/northstarcpp/docs/VFX_REFERENCE_PARITY.md)
- [engine/northstarcpp/docs/weather/RAIN_COLLISION_SURFACE_INTEGRATION_2026-11-23.md](../engine/northstarcpp/docs/weather/RAIN_COLLISION_SURFACE_INTEGRATION_2026-11-23.md)
- [engine/northstarcpp/docs/weather/RPF9_WEATHER_REFERENCE_IMPORT_2026-11-23.md](../engine/northstarcpp/docs/weather/RPF9_WEATHER_REFERENCE_IMPORT_2026-11-23.md)
- [engine/northstarcpp/docs/weather/WIND_INTERACTIONS_SOURCE_AUDIT_2026-11-23.md](../engine/northstarcpp/docs/weather/WIND_INTERACTIONS_SOURCE_AUDIT_2026-11-23.md)
- [engine/northstarcpp/modules/render/README.md](../engine/northstarcpp/modules/render/README.md)
- [engine/northstarcpp/modules/ui/cef/README.md](../engine/northstarcpp/modules/ui/cef/README.md)
- [engine/northstarcpp/resources/sharedAssets/api/core/MODULES.md](../engine/northstarcpp/resources/sharedAssets/api/core/MODULES.md)
- [engine/northstarcpp/resources/sharedAssets/api/README.md](../engine/northstarcpp/resources/sharedAssets/api/README.md)
- [engine/northstarcpp/resources/sharedAssets/api/ui/README.md](../engine/northstarcpp/resources/sharedAssets/api/ui/README.md)
- [engine/northstarcpp/resources/sharedAssets/audio/weather/README.md](../engine/northstarcpp/resources/sharedAssets/audio/weather/README.md)
- [engine/northstarcpp/resources/sharedAssets/characters/README.md](../engine/northstarcpp/resources/sharedAssets/characters/README.md)
- [engine/northstarcpp/resources/sharedAssets/characters/SKELETON_REGISTRY.md](../engine/northstarcpp/resources/sharedAssets/characters/SKELETON_REGISTRY.md)
- [engine/northstarcpp/resources/sharedAssets/README.md](../engine/northstarcpp/resources/sharedAssets/README.md)

### tests (1)

- [tests/fixtures/legacy_fps_project/README.md](../tests/fixtures/legacy_fps_project/README.md)

### tools (4)

- [tools/templates/abby_pistol_demo/README.md](../tools/templates/abby_pistol_demo/README.md)
- [tools/templates/moving_cities/README.md](../tools/templates/moving_cities/README.md)
- [tools/ts_sdk/README.md](../tools/ts_sdk/README.md)
- [tools/v8_provider_sidecar/README.md](../tools/v8_provider_sidecar/README.md)

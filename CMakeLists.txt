cmake_minimum_required(VERSION 3.21)
# NorthStarCpp GNU GCC project; staged modernization of the engine modules.
project(NorthStarCpp VERSION 0.8.0 LANGUAGES C CXX)
# Stable numeric ABI/package version and separate prerelease identity.
# CMake project(VERSION) cannot include semver suffixes.
set(NORTHSTARCPP_RELEASE_CHANNEL "alpha" CACHE STRING "SemVer prerelease channel; empty for stable releases")
if(NORTHSTARCPP_RELEASE_CHANNEL MATCHES "[^a-zA-Z0-9.-]")
    message(FATAL_ERROR "Invalid prerelease channel")
endif()
if(NORTHSTARCPP_RELEASE_CHANNEL)
    set(NORTHSTARCPP_RELEASE_VERSION "${PROJECT_VERSION}-${NORTHSTARCPP_RELEASE_CHANNEL}")
else()
    set(NORTHSTARCPP_RELEASE_VERSION "${PROJECT_VERSION}")
endif()
message(STATUS "NorthStar release version: ${NORTHSTARCPP_RELEASE_VERSION}")
if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    message(FATAL_ERROR "Use GNU GCC/G++ (MinGW-w64 on Windows) for this port.")
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
include(tools/cmake/NorthStarPaths.cmake)
include(tools/cmake/NorthStarBuildLayout.cmake)
include(CTest)
include(tools/cmake/NorthStarModules.cmake)
# Owned public ABI headers are a first-class engine module.
# The sdk/include directory is created only when installing a package.
add_library(northstarcpp_api INTERFACE)
target_include_directories(northstarcpp_api INTERFACE
    "$<BUILD_INTERFACE:${NORTHSTARCPP_PUBLIC_INCLUDE_DIR}>"
    "$<INSTALL_INTERFACE:sdk/include>")
install(TARGETS northstarcpp_api EXPORT NorthStarCppTargets COMPONENT SDK)
# Compiles an unmodified original engine header; not the entire engine.
add_executable(northstarcpp_portability_smoke tests/northstarcpp_portability_smoke.cpp)
target_include_directories(northstarcpp_portability_smoke PRIVATE "${NORTHSTARCPP_PUBLIC_INCLUDE_DIR}")
if(BUILD_TESTING)
    add_test(NAME northstarcpp_legacy_random32 COMMAND northstarcpp_portability_smoke)
    add_test(NAME northstarcpp_engine_layout
        COMMAND "${CMAKE_COMMAND}" "-DROOT=${PROJECT_SOURCE_DIR}"
        -P "${PROJECT_SOURCE_DIR}/tests/engine_layout_smoke.cmake")
    find_package(Python3 COMPONENTS Interpreter QUIET)
    # Release guard: gameplay/root scripts must never bypass owning native adapters.
    find_program(NORTHSTARCPP_NODE_EXECUTABLE NAMES node node.exe)
    if(NORTHSTARCPP_NODE_EXECUTABLE)
        foreach(_sdk_gate IN ITEMS
                engine_api_adapter_boundaries_smoke
                engine_api_navigation_smoke
                engine_api_three_layer_parity_smoke
                engine_api_lifecycle_smoke
                engine_api_event_timer_regression
                engine_api_script_lifetime_smoke
                engine_api_factory_ownership_smoke
                engine_api_contract_freshness_smoke
                engine_api_contract_scanner_smoke
                engine_api_spatial_contract_smoke
                weapon_profile_validation_smoke
                native_female_character_prefab_smoke)
            add_test(NAME northstarcpp_${_sdk_gate}
                COMMAND "${NORTHSTARCPP_NODE_EXECUTABLE}"
                    "${PROJECT_SOURCE_DIR}/tests/${_sdk_gate}.cjs")
            set_tests_properties(northstarcpp_${_sdk_gate} PROPERTIES
                WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 30)
        endforeach()
    endif()
    if(Python3_Interpreter_FOUND)
        add_test(NAME northstarcpp_wardrobe_catalog_emitter
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tests/test_wardrobe_catalog_emitter.py")
        set_tests_properties(northstarcpp_wardrobe_catalog_emitter PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 30)
        if(WIN32)
            add_test(NAME northstarcpp_player_cloud_profile_runtime
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tests/player_cloud_profile_runtime_smoke.py"
                "$<TARGET_FILE:northstarcpp_player>"
                "$<TARGET_FILE:northstarcpp_physics_jolt>")
        set_tests_properties(northstarcpp_player_cloud_profile_runtime PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 45)
        add_test(NAME northstarcpp_player_sdk_three_layer_runtime
                COMMAND "${Python3_EXECUTABLE}"
                    "${PROJECT_SOURCE_DIR}/tests/player_sdk_three_layer_runtime_smoke.py"
                    "$<TARGET_FILE:northstarcpp_player>"
                    "$<TARGET_FILE:northstarcpp_physics_jolt>")
            set_tests_properties(northstarcpp_player_sdk_three_layer_runtime PROPERTIES
                WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 45)
            add_test(NAME northstarcpp_npc_navigation_runtime
                COMMAND "${Python3_EXECUTABLE}"
                    "${PROJECT_SOURCE_DIR}/tests/player_npc_navigation_runtime_smoke.py"
                    "$<TARGET_FILE:northstarcpp_player>"
                    "$<TARGET_FILE:northstarcpp_physics_jolt>")
            set_tests_properties(northstarcpp_npc_navigation_runtime PROPERTIES
                WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 40)
        endif()
        add_test(NAME northstarcpp_architecture_layout
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tools/verify_architecture.py" --json)
        set_tests_properties(northstarcpp_architecture_layout PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 30)
        # Retirement gate prevents an obsolete provider from re-entering the build.
        add_test(NAME northstarcpp_retired_provider_liveness
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tools/dev/source_liveness_audit.py"
                --fail-on-retired-build)
        set_tests_properties(northstarcpp_retired_provider_liveness PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 60)
        add_test(NAME northstarcpp_workspace_migration_wave1
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tools/dev/migrate_workspace_wave1_20261120.py"
                --check)
        set_tests_properties(northstarcpp_workspace_migration_wave1 PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 30)
        add_test(NAME northstarcpp_workspace_migration_wave2
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tools/dev/migrate_workspace_wave2_20261120.py"
                --check)
        set_tests_properties(northstarcpp_workspace_migration_wave2 PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 30)
        add_test(NAME northstarcpp_documentation_audit
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tools/docs_audit.py" --check)
        set_tests_properties(northstarcpp_documentation_audit PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 40)
        add_test(NAME northstarcpp_skeleton_registry
            COMMAND "${Python3_EXECUTABLE}" -m unittest
                tests.test_engine_skeleton_registry tests.test_native_humanoid_skeletons -v)
        set_tests_properties(northstarcpp_skeleton_registry PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 30)
        add_test(NAME northstarcpp_female_urban_prefab_migration
            COMMAND "${Python3_EXECUTABLE}" -m unittest
                tests.test_female_urban_prefab_migration -v)
        set_tests_properties(northstarcpp_female_urban_prefab_migration PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 55)
        add_test(NAME northstarcpp_single_build_layout
            COMMAND "${Python3_EXECUTABLE}" -m unittest discover
                -s tests -p test_build_layout.py -v)
        set_tests_properties(northstarcpp_single_build_layout PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 35)
        add_executable(northstarcpp_light_kinds_smoke
            tests/render_light_kinds_smoke.cpp)
        target_link_libraries(northstarcpp_light_kinds_smoke PRIVATE
            northstarcpp_api northstarcpp_math)
        add_test(NAME northstarcpp_light_kinds
            COMMAND "$<TARGET_FILE:northstarcpp_light_kinds_smoke>")
        add_test(NAME northstarcpp_foundation_inventory
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tools/verify_foundation_runtime.py" --json)
        set_tests_properties(northstarcpp_foundation_inventory PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 30)
        add_test(NAME northstarcpp_foundation_header_migration
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tools/migrate_active_foundation_headers.py" --verify)
        set_tests_properties(northstarcpp_foundation_header_migration PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 30)
        add_test(NAME northstarcpp_game_distribution
            COMMAND "${Python3_EXECUTABLE}" -m unittest tests.test_game_dist -v)
        set_tests_properties(northstarcpp_game_distribution PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 60)
        add_test(NAME northstarcpp_split_distribution
            COMMAND "${Python3_EXECUTABLE}" -m unittest tests.test_split_distribution -v)
        set_tests_properties(northstarcpp_split_distribution PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 45)
        add_test(NAME northstarcpp_qt_distribution
            COMMAND "${Python3_EXECUTABLE}" -m unittest tests.test_qt_runtime -v)
        set_tests_properties(northstarcpp_qt_distribution PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 60)
        add_test(NAME northstarcpp_qa_reporter
            COMMAND "${Python3_EXECUTABLE}" -m unittest tests.test_qa_runner -v)
        set_tests_properties(northstarcpp_qa_reporter PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" TIMEOUT 45)
        # Explicit QA report target. Build the engine first (or use
        # tools.qa_runner --build) to avoid recursive Ninja invocations.
        add_custom_target(northstarcpp_qa
            COMMAND "${Python3_EXECUTABLE}" -m tools.qa_runner
                --profile full
                --build-dir "${PROJECT_BINARY_DIR}"
                --ctest "${CMAKE_CTEST_COMMAND}"
                --cmake "${CMAKE_COMMAND}"
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            COMMENT "Running NorthStar Engine QA and publishing JSON/JUnit/HTML reports"
            USES_TERMINAL VERBATIM)
    endif()
endif()

if(WIN32)
    # Legacy SDK Boost still uses shared Spirit Classic parser state.
    # Native Player and its background decoders require the reentrant
    # PropertyTree parser from the toolchain's Boost headers.
    find_package(Boost 1.59 CONFIG REQUIRED)
    if(NOT MINGW)
        message(FATAL_ERROR "The Windows targets require GCC from MinGW-w64.")
    endif()
    set(ZLIB_USE_STATIC_LIBS ON)
    get_filename_component(northstarcpp_compiler_bin "${CMAKE_C_COMPILER}" DIRECTORY)
    get_filename_component(northstarcpp_toolchain_root "${northstarcpp_compiler_bin}" DIRECTORY)
    if(NOT DEFINED ZLIB_ROOT)
        set(ZLIB_ROOT "${northstarcpp_toolchain_root}")
    endif()
    find_package(ZLIB REQUIRED)
    if(NOT ZLIB_LIBRARY_RELEASE OR ZLIB_LIBRARY_RELEASE MATCHES "[.]dll[.]a$")
        message(FATAL_ERROR "Install the static MinGW-w64 zlib library")
    endif()
    set(blake3_dir "${NORTHSTARCPP_VENDOR_SOURCE_DIR}/blake3-1.8.7")
    add_library(northstarcpp_blake3 STATIC
        "${blake3_dir}/blake3.c" "${blake3_dir}/blake3_dispatch.c" "${blake3_dir}/blake3_portable.c")
    target_include_directories(northstarcpp_blake3 PUBLIC "$<BUILD_INTERFACE:${blake3_dir}>")
    target_compile_definitions(northstarcpp_blake3 PRIVATE BLAKE3_NO_SSE2 BLAKE3_NO_SSE41
        BLAKE3_NO_AVX2 BLAKE3_NO_AVX512 BLAKE3_USE_NEON=0)
    northstarcpp_unprefix_module_output(northstarcpp_blake3)
    # Build Windows icon resources into native applications.
    enable_language(RC)
    set(northstarcpp_math_dir engine/northstarcpp/modules/core)
    add_library(northstarcpp_math STATIC
        "engine/northstarcpp/modules/geometry/geometry_primitives.cpp"
        "engine/northstarcpp/modules/core/math_types.cpp"
        "engine/northstarcpp/modules/core/geometry.cpp"
        "engine/northstarcpp/modules/core/collision_queries.cpp"
        "${northstarcpp_math_dir}/math_aabb.cpp"
        "${northstarcpp_math_dir}/math_aabb_plane.cpp"
        "${northstarcpp_math_dir}/math_constants.cpp"
        "${northstarcpp_math_dir}/math_cuboid.cpp"
        "${northstarcpp_math_dir}/math_cylinder.cpp"
        "${northstarcpp_math_dir}/math_float3.cpp"
        "${northstarcpp_math_dir}/math_float4x4.cpp"
        "${northstarcpp_math_dir}/math_frustum.cpp"
        "${northstarcpp_math_dir}/math_obb.cpp"
        "${northstarcpp_math_dir}/math_quaternion.cpp"
        "${northstarcpp_math_dir}/math_sphere.cpp"
    )
    northstarcpp_unprefix_module_output(northstarcpp_math)
    target_link_libraries(northstarcpp_math PUBLIC northstarcpp_api)
    # Legacy geometry translation unit includes the core-local pch.h.
    target_include_directories(northstarcpp_math PRIVATE
        "${PROJECT_SOURCE_DIR}/engine/northstarcpp/modules/core")

    target_include_directories(northstarcpp_math

        PUBLIC "$<BUILD_INTERFACE:${NORTHSTARCPP_PUBLIC_INCLUDE_DIR}>"
               "$<INSTALL_INTERFACE:sdk/include>")
    target_compile_features(northstarcpp_math PUBLIC cxx_std_17)
    target_compile_definitions(northstarcpp_math PRIVATE NORTHSTARCPP_STATIC_LIBRARIES NORTHSTARCPP_STANDALONE_MATH)

    # Native original foundation sources, compiled in-tree with GCC.
    # This is not a wrapper/bridge: the actual 2008-2010 implementations
    # provide their existing northstarcpp:: functions and classes.
    add_library(northstarcpp_core STATIC
        "engine/northstarcpp/modules/geometry/geometry_utils.cpp"
        "${northstarcpp_math_dir}/strings_functions.cpp"
        "${northstarcpp_math_dir}/buffer_string.cpp"
        "${northstarcpp_math_dir}/fs_path.cpp"
        "${northstarcpp_math_dir}/fs_path_win.cpp"
        "engine/northstarcpp/modules/time/timing_functions_win.cpp")
    northstarcpp_unprefix_module_output(northstarcpp_core)
    target_include_directories(northstarcpp_core

        PUBLIC "$<BUILD_INTERFACE:${NORTHSTARCPP_PUBLIC_INCLUDE_DIR}>"
               "$<INSTALL_INTERFACE:sdk/include>")
    target_compile_features(northstarcpp_core PUBLIC cxx_std_17)
    target_compile_definitions(northstarcpp_core PRIVATE
        NORTHSTARCPP_STATIC_LIBRARIES NORTHSTARCPP_STANDALONE_MATH)
    # Keep the native foundation string API warning-free on GCC.
    # Prefer correcting character terminators over suppressing diagnostics.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(northstarcpp_core PRIVATE
            -Werror=conversion-null)
    endif()
    target_link_libraries(northstarcpp_core PUBLIC northstarcpp_math)
    if(BUILD_TESTING)
        add_executable(northstarcpp_math_smoke tests/math_smoke.cpp)
        target_link_libraries(northstarcpp_math_smoke PRIVATE
            northstarcpp_math northstarcpp_core)

        target_compile_definitions(northstarcpp_math_smoke PRIVATE
            NORTHSTARCPP_STATIC_LIBRARIES NORTHSTARCPP_STANDALONE_MATH)
        add_test(NAME northstarcpp_math COMMAND northstarcpp_math_smoke)
        add_executable(northstarcpp_gameplay_framework_smoke
            tests/gameplay_framework_smoke.cpp)
        target_link_libraries(northstarcpp_gameplay_framework_smoke PRIVATE
            northstarcpp_math northstarcpp_core)
        target_compile_definitions(northstarcpp_gameplay_framework_smoke PRIVATE
            NORTHSTARCPP_STATIC_LIBRARIES NORTHSTARCPP_STANDALONE_MATH)
        add_executable(northstarcpp_navigation_navmesh_smoke
            tests/navigation_navmesh_smoke.cpp)
        target_link_libraries(northstarcpp_navigation_navmesh_smoke PRIVATE
            northstarcpp_math northstarcpp_core)
        target_compile_definitions(northstarcpp_navigation_navmesh_smoke PRIVATE
            NORTHSTARCPP_STATIC_LIBRARIES NORTHSTARCPP_STANDALONE_MATH)
        add_executable(northstarcpp_navigation_crowd_smoke
            tests/navigation_crowd_smoke.cpp)
        target_link_libraries(northstarcpp_navigation_crowd_smoke PRIVATE
            northstarcpp_math northstarcpp_core)
        target_compile_definitions(northstarcpp_navigation_crowd_smoke PRIVATE
            NORTHSTARCPP_STATIC_LIBRARIES NORTHSTARCPP_STANDALONE_MATH)
        add_test(NAME northstarcpp_navigation_crowd
            COMMAND northstarcpp_navigation_crowd_smoke)
        add_test(NAME northstarcpp_navigation_navmesh
            COMMAND northstarcpp_navigation_navmesh_smoke)
        foreach(_npc_test IN ITEMS navigation_groups navigation_trail navigation_agent)
            add_executable(northstarcpp_${_npc_test}_smoke
                tests/${_npc_test}_smoke.cpp)
            target_link_libraries(northstarcpp_${_npc_test}_smoke PRIVATE
                northstarcpp_math northstarcpp_core)
            target_compile_definitions(northstarcpp_${_npc_test}_smoke PRIVATE
                NORTHSTARCPP_STATIC_LIBRARIES NORTHSTARCPP_STANDALONE_MATH)
            add_test(NAME northstarcpp_${_npc_test}
                COMMAND northstarcpp_${_npc_test}_smoke)
        endforeach()
        add_test(NAME northstarcpp_gameplay_framework
            COMMAND northstarcpp_gameplay_framework_smoke)
    endif()

    set(FLECS_STATIC ON CACHE BOOL "" FORCE)
    set(FLECS_SHARED OFF CACHE BOOL "" FORCE)
    set(FLECS_TESTS OFF CACHE BOOL "" FORCE)
    set(FLECS_PIC OFF CACHE BOOL "" FORCE)
    # Editable engine-owned sources become one external VFS pack on build.
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    # Qt's standalone RCC only runs at build time: the generated bytes
    # are shipped inside the .nsp and loaded dynamically by the editor.
    find_program(NORTHSTARCPP_QT_RCC NAMES rcc rcc.exe
        HINTS "${northstarcpp_toolchain_root}/share/qt6/bin"
              "${northstarcpp_compiler_bin}"
        REQUIRED)
    set(NORTHSTARCPP_SHARED_ASSET_ROOT
        "${PROJECT_SOURCE_DIR}/engine/northstarcpp/resources/sharedAssets")
    # Five independently packed DEFLATE NSP archives, mounted by VFS
    # from the executable's ./archive directory.
    set(NORTHSTARCPP_NSP_GROUPS audio textures models system api)
    set(NORTHSTARCPP_SHARED_NSP_PACKS "")
    foreach(_group IN LISTS NORTHSTARCPP_NSP_GROUPS)
        list(APPEND NORTHSTARCPP_SHARED_NSP_PACKS
            "${PROJECT_BINARY_DIR}/archive/northstar_${_group}.nsp")
    endforeach()
    # Existing smoke tests refer to the pack with model/prefab fixtures.
    set(NORTHSTARCPP_SHARED_NSP "${PROJECT_BINARY_DIR}/archive/northstar_models.nsp")
    # One source snapshot drives stable member IDs, dependency cook keys,
    # DDC metadata and the deterministic runtime NSP package.
    set(NORTHSTARCPP_SHARED_ASSET_REGISTRY
        "${PROJECT_BINARY_DIR}/asset-registry/northstar_shared.json")
    set(NORTHSTARCPP_SHARED_ASSET_DDC
        "${PROJECT_BINARY_DIR}/derived-data/shared")
    set(NORTHSTARCPP_SHARED_ASSET_COOK_MANIFEST
        "${PROJECT_BINARY_DIR}/asset-registry/northstar_shared_cook.json")
    # Asset additions/removals are build inputs, never CMake graph inputs.
    # Filter with the same inventory as the registry, before touching the stamp.
    set(NORTHSTARCPP_SHARED_ASSET_STAMP
        "${PROJECT_BINARY_DIR}/asset-registry/northstar_shared_inputs.json")
    add_custom_target(northstarcpp_shared_asset_inputs
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/shared_asset_stamp.py"
            "${NORTHSTARCPP_SHARED_ASSET_ROOT}" "${NORTHSTARCPP_SHARED_ASSET_STAMP}"
        BYPRODUCTS "${NORTHSTARCPP_SHARED_ASSET_STAMP}"
        VERBATIM)
    add_custom_command(
        OUTPUT ${NORTHSTARCPP_SHARED_NSP_PACKS}
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/asset_pipeline.py"
            --root "${NORTHSTARCPP_SHARED_ASSET_ROOT}"
            --state "${NORTHSTARCPP_SHARED_ASSET_REGISTRY}"
            --namespace northstar-engine --target shared-nsp-v1
            --apply --retain-missing --cache "${NORTHSTARCPP_SHARED_ASSET_DDC}"
            --manifest "${NORTHSTARCPP_SHARED_ASSET_COOK_MANIFEST}"
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/pack_nsp.py"
            --root "${NORTHSTARCPP_SHARED_ASSET_ROOT}" --out "${PROJECT_BINARY_DIR}/archive"
            --publish-groups
            --qt-rcc "${NORTHSTARCPP_QT_RCC}"
            --asset-registry "${NORTHSTARCPP_SHARED_ASSET_REGISTRY}"
        DEPENDS "${PROJECT_SOURCE_DIR}/tools/pack_nsp.py"
                "${PROJECT_SOURCE_DIR}/tools/asset_pipeline.py"
                "${PROJECT_SOURCE_DIR}/tools/repair_mt28_material_slots.py"
                "${PROJECT_SOURCE_DIR}/tools/shared_asset_stamp.py"
                "${NORTHSTARCPP_SHARED_ASSET_STAMP}"
                northstarcpp_shared_asset_inputs
        COMMENT "Packing NorthStar category NSP archives (direct VFS discovery)"
        VERBATIM)
    add_custom_target(northstarcpp_shared_nsp ALL
        DEPENDS ${NORTHSTARCPP_SHARED_NSP_PACKS})

    add_subdirectory(sdk/vendor/flecs EXCLUDE_FROM_ALL)
    add_subdirectory(engine/northstarcpp)
    northstarcpp_finalize_modules()

    if(BUILD_TESTING)
        add_executable(northstarcpp_nsp_vfs_smoke tests/nsp_vfs_smoke.cpp)
        target_include_directories(northstarcpp_nsp_vfs_smoke PRIVATE
            "${NORTHSTARCPP_PUBLIC_INCLUDE_DIR}")
        target_link_options(northstarcpp_nsp_vfs_smoke PRIVATE -static)
        add_dependencies(northstarcpp_nsp_vfs_smoke
            northstarcpp_assets_directory northstarcpp_shared_nsp)
        add_test(NAME northstarcpp_nsp_vfs
            COMMAND "$<TARGET_FILE:northstarcpp_nsp_vfs_smoke>"
                "$<TARGET_FILE:northstarcpp_assets_directory>"
                "${NORTHSTARCPP_SHARED_NSP}" "${NORTHSTARCPP_SHARED_ASSET_ROOT}")
        set_tests_properties(northstarcpp_nsp_vfs PROPERTIES TIMEOUT 45)
        add_test(NAME northstarcpp_nsp_deflate
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tests/nsp_deflate_smoke.py"
                --helper "$<TARGET_FILE:northstarcpp_nsp_vfs_smoke>"
                --dll "$<TARGET_FILE:northstarcpp_assets_directory>")
        set_tests_properties(northstarcpp_nsp_deflate PROPERTIES TIMEOUT 50)
        add_test(NAME northstarcpp_nsp_publish
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/nsp_publish_smoke.py")
        set_tests_properties(northstarcpp_nsp_publish PROPERTIES TIMEOUT 30)
        add_test(NAME northstarcpp_nsp_verify
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/pack_nsp.py"
                --verify "${NORTHSTARCPP_SHARED_NSP}")
        set_tests_properties(northstarcpp_nsp_verify PROPERTIES TIMEOUT 45)
        add_test(NAME northstarcpp_asset_pipeline_identity
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tests/asset_pipeline_smoke.py")
        set_tests_properties(northstarcpp_asset_pipeline_identity PROPERTIES TIMEOUT 30)
        add_executable(northstarcpp_nsp_discovery_smoke tests/nsp_discovery_smoke.cpp)
        target_link_libraries(northstarcpp_nsp_discovery_smoke PRIVATE
            northstarcpp_runtime)
        target_link_options(northstarcpp_nsp_discovery_smoke PRIVATE -static)
        add_dependencies(northstarcpp_nsp_discovery_smoke
            northstarcpp_assets_directory northstarcpp_shared_nsp)
        add_test(NAME northstarcpp_nsp_discovery
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tests/nsp_discovery_smoke.py"
                "$<TARGET_FILE:northstarcpp_nsp_discovery_smoke>"
                "$<TARGET_FILE:northstarcpp_assets_directory>"
                "${NORTHSTARCPP_SHARED_NSP}")
        set_tests_properties(northstarcpp_nsp_discovery PROPERTIES TIMEOUT 60)
    endif()
    foreach(_nsp_consumer IN ITEMS northstarcpp_runtime northstarcpp_assets_directory
            northstarcpp_player northstarcpp_editor_qt northstarcpp_asset_browser)
        if(TARGET ${_nsp_consumer})
            add_dependencies(${_nsp_consumer} northstarcpp_shared_nsp)
        endif()
    endforeach()

    # Standalone tool source is maintained independently of the historical archive.
    set(shader_generator_dir tools/shader_generator)
    add_executable(shader_generator
        "${shader_generator_dir}/shader_generator_entry_point.cpp"
        "${shader_generator_dir}/shader_compiler.cpp"
    )

    # Embed the dedicated Shader Generator icon and Windows VERSIONINFO in the EXE.
    set(NORTHSTARCPP_SHADER_ICON_FILE "${NORTHSTARCPP_ENGINE_ICONS_DIR}/shader_generator.ico")
    if(NOT EXISTS "${NORTHSTARCPP_SHADER_ICON_FILE}")
        message(FATAL_ERROR "Required Shader Generator icon missing: ${NORTHSTARCPP_SHADER_ICON_FILE}")
    endif()
    file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/generated")
    configure_file(
        "${NORTHSTARCPP_ENGINE_RESOURCES_DIR}/shader_generator.rc.in"
        "${PROJECT_BINARY_DIR}/generated/shader_generator.rc" @ONLY)
    target_sources(shader_generator PRIVATE "${PROJECT_BINARY_DIR}/generated/shader_generator.rc")
    target_include_directories(shader_generator PRIVATE
        "${NORTHSTARCPP_ENGINE_RESOURCES_DIR}")
    target_include_directories(shader_generator SYSTEM PRIVATE ${NORTHSTARCPP_VENDOR_INCLUDE_DIR})
    target_link_libraries(shader_generator PRIVATE d3dcompiler_47 d3dx9_43 dxguid winmm)
    target_link_options(shader_generator PRIVATE -static)

    if(BUILD_TESTING)
        add_test(NAME northstarcpp_shader_generator
            COMMAND "${CMAKE_COMMAND}"
                "-DSHADER_GENERATOR=$<TARGET_FILE:shader_generator>"
                "-DTEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/shader_generator_smoke"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/shader_generator_smoke.cmake"
        )
    endif()


    if(BUILD_TESTING)
        # Assert the compiled PE embeds the dedicated ICO and Windows VERSIONINFO.
        add_executable(northstarcpp_shader_generator_resources_smoke
            tests/shader_generator_resources_smoke.cpp)
        target_include_directories(northstarcpp_shader_generator_resources_smoke PRIVATE
            "${NORTHSTARCPP_ENGINE_RESOURCES_DIR}")
        target_link_libraries(northstarcpp_shader_generator_resources_smoke PRIVATE version)
        target_link_options(northstarcpp_shader_generator_resources_smoke PRIVATE -static)
        add_test(NAME northstarcpp_shader_generator_resources
            COMMAND "$<TARGET_FILE:northstarcpp_shader_generator_resources_smoke>"
                "$<TARGET_FILE:shader_generator>" "${PROJECT_VERSION}.0")
    endif()

    include(CMakePackageConfigHelpers)
    configure_package_config_file(
        "${PROJECT_SOURCE_DIR}/tools/cmake/NorthStarCppConfig.cmake.in"
        "${PROJECT_BINARY_DIR}/NorthStarCppConfig.cmake"
        INSTALL_DESTINATION "sdk/lib/cmake/NorthStarCpp")
    write_basic_package_version_file(
        "${PROJECT_BINARY_DIR}/NorthStarCppConfigVersion.cmake"
        VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMajorVersion)
    install(EXPORT NorthStarCppTargets NAMESPACE NorthStarCpp::
        FILE NorthStarCppTargets.cmake
        DESTINATION sdk/lib/cmake/NorthStarCpp COMPONENT SDK)
    install(FILES "${PROJECT_BINARY_DIR}/NorthStarCppConfig.cmake"
                  "${PROJECT_BINARY_DIR}/NorthStarCppConfigVersion.cmake"
        DESTINATION sdk/lib/cmake/NorthStarCpp COMPONENT SDK)

    # Installable build artifacts have explicit roles; packaging never searches for random DLLs.
    install(TARGETS northstarcpp_math northstarcpp_core
            northstarcpp_models northstarcpp_animation
            northstarcpp_blake3 EXPORT NorthStarCppTargets
        ARCHIVE DESTINATION sdk/lib COMPONENT SDK)
    install(FILES "${ZLIB_LIBRARY_RELEASE}" DESTINATION sdk/lib RENAME libz.a COMPONENT SDK)
    install(FILES "${blake3_dir}/LICENSE_CC0" DESTINATION licenses RENAME blake3.txt COMPONENT Licenses)
    install(FILES "${NORTHSTARCPP_VENDOR_SOURCE_DIR}/zlib-license.txt"
        DESTINATION licenses RENAME zlib.txt COMPONENT Licenses)
    install(FILES "${NORTHSTARCPP_VENDOR_ROOT}/bcdec/LICENSE"
        DESTINATION licenses RENAME bcdec.txt COMPONENT Licenses)
    install(TARGETS shader_generator RUNTIME DESTINATION tools COMPONENT Tools)
    install(DIRECTORY "${NORTHSTARCPP_PUBLIC_INCLUDE_DIR}/northstarcpp"
        DESTINATION sdk/include COMPONENT SDK
        FILES_MATCHING PATTERN "*.h" PATTERN "*.hpp")
    # The maintained foundation header subset is installed from modules/api/include.
    # Historical archives are no longer copied into SDK distributions.

    # Runtime defaults: editable bootstrap.json beside all installed EXEs.
    # The config is optional at runtime; if deleted the native safe defaults
    # still keep the logging console hidden.
    install(FILES "${PROJECT_SOURCE_DIR}/config/bootstrap.example.json"
        DESTINATION bin RENAME bootstrap.json COMPONENT Runtime)

    # Runtime includes the archive, never a loose sharedAssets directory.
    # Ship every NSP assembled into ./archive, not only the engine baseline.
    install(DIRECTORY "${PROJECT_BINARY_DIR}/archive/"
        DESTINATION bin/archive COMPONENT Runtime
        FILES_MATCHING PATTERN "*.nsp"
        PATTERN "northstar_shared*.nsp" EXCLUDE
        PATTERN "northstar_*.????????????????????.nsp" EXCLUDE)

    install(FILES "${PROJECT_SOURCE_DIR}/README.md"
        DESTINATION documentation COMPONENT Documentation)
    install(FILES "${PROJECT_SOURCE_DIR}/docs/START_HERE.md"
                  "${PROJECT_SOURCE_DIR}/docs/release/GCC_DEVELOPMENT_SHELL.md"
                  "${PROJECT_SOURCE_DIR}/docs/release/DISTRIBUTION.md"
                  "${PROJECT_SOURCE_DIR}/docs/release/ENGINE_CLIENT_SPLIT_0_7_0.md"
                  "${PROJECT_SOURCE_DIR}/docs/ui/NSP_UI_RESOURCES.md"
                  "${PROJECT_SOURCE_DIR}/docs/architecture/MODULES.md"
                  "${PROJECT_SOURCE_DIR}/docs/physics/JOLT_PHYSICS.md"
                  "${PROJECT_SOURCE_DIR}/docs/editor/PROJECT_BROWSER.md"
                  "${PROJECT_SOURCE_DIR}/docs/editor/PROJECT_BROWSER_QT.md"
                  "${PROJECT_SOURCE_DIR}/docs/release/BRANDING.md"
                  "${PROJECT_SOURCE_DIR}/docs/world/SCENE_V3_STREAMING.md"
                  "${PROJECT_SOURCE_DIR}/docs/architecture/ENGINE_LAYOUT.md"
                  "${PROJECT_SOURCE_DIR}/docs/architecture/ARCHITECTURE.md"
                  "${PROJECT_SOURCE_DIR}/docs/release/GAME_DISTRIBUTION.md"
                  "${PROJECT_SOURCE_DIR}/docs/architecture/CRASH_REPORTING.md"
                  "${PROJECT_SOURCE_DIR}/docs/camera/CAMERA_SYSTEM.md"
                  "${PROJECT_SOURCE_DIR}/docs/assets/VFS_SHARED_ASSETS.md"
                  "${PROJECT_SOURCE_DIR}/docs/architecture/LOGGER.md"
                  "${PROJECT_SOURCE_DIR}/docs/release/ENGINE_MIGRATION_STATUS.md"
                  "${PROJECT_SOURCE_DIR}/docs/architecture/FLECS_ECS.md"
                  "${PROJECT_SOURCE_DIR}/docs/architecture/PERLIN_API.md"
                  "${PROJECT_SOURCE_DIR}/docs/ui/UI_API.md"
                  "${PROJECT_SOURCE_DIR}/docs/editor/QT_CONTENT_BROWSER.md"
                  "${PROJECT_SOURCE_DIR}/docs/editor/EDITOR_WORKSPACE.md"
                  "${PROJECT_SOURCE_DIR}/docs/architecture/PERLIN_INTEGRATION.md"
                  "${PROJECT_SOURCE_DIR}/docs/scripting/SCRIPTING_API.md"
                  "${PROJECT_SOURCE_DIR}/docs/gameplay/SAVE_GAME.md"
                  "${PROJECT_SOURCE_DIR}/docs/gameplay/PREFABS.md"
                  "${PROJECT_SOURCE_DIR}/docs/world/BINARY_SCENES.md"
                  "${PROJECT_SOURCE_DIR}/docs/release/SERIOUS_ENGINE_PARITY_2026-11-14.md"
                  "${PROJECT_SOURCE_DIR}/docs/scripting/V8_PROVIDER_UCRT64.md"
                  "${PROJECT_SOURCE_DIR}/docs/scripting/PROJECT_SCRIPTING_BRIDGE.md"
                  "${PROJECT_SOURCE_DIR}/docs/scripting/SCRIPT_FIRST_GAMEPLAY_MIGRATION.md"
                  "${PROJECT_SOURCE_DIR}/docs/animation/SCENE_ANIMATION_RUNTIME.md"
                  "${PROJECT_SOURCE_DIR}/docs/assets/STATIC_MESH_OBJ_PIPELINE.md"
                  "${PROJECT_SOURCE_DIR}/docs/release/FULL_ENGINE_READINESS_AUDIT_2026-11-14.md"
                  "${PROJECT_SOURCE_DIR}/config/bootstrap.example.json"
        DESTINATION documentation COMPONENT Documentation)
    install(FILES "${NORTHSTARCPP_VENDOR_ROOT}/flecs/LICENSE"
        DESTINATION licenses RENAME flecs.txt COMPONENT Licenses)
    install(FILES "${NORTHSTARCPP_VENDOR_SOURCE_DIR}/JoltPhysics/LICENSE"
        DESTINATION licenses RENAME jolt.txt COMPONENT Licenses)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(_engine "${PROJECT_SOURCE_DIR}/engine/northstarcpp/modules")
    add_library(northstarcpp_perlin_runtime STATIC
        "${_engine}/host/module_loader.cpp" "${_engine}/host/perlin.cpp")
    target_include_directories(northstarcpp_perlin_runtime
        PUBLIC "${NORTHSTARCPP_PUBLIC_INCLUDE_DIR}"
        PRIVATE "${_engine}/host" "${_engine}/shared")
    target_include_directories(northstarcpp_perlin_runtime SYSTEM PRIVATE
        "${Boost_INCLUDE_DIRS}")
    target_link_libraries(northstarcpp_perlin_runtime PRIVATE ${CMAKE_DL_LIBS})
    northstarcpp_builtin_module(northstarcpp_perlin_runtime perlin improved
        "${_engine}/perlin/improved/improved.cpp")
    northstarcpp_builtin_module(northstarcpp_perlin_runtime ui native
        "${_engine}/ui/native/native.cpp")
    northstarcpp_builtin_registry(northstarcpp_perlin_runtime)

    if(BUILD_TESTING)
        northstarcpp_test_perlin_override(northstarcpp_perlin_runtime)
    endif()
endif()

# Embed standard Windows FileInfo for all first-party EXE and DLL targets.
# Third-party redistributables keep the vendor's copyright/version resources.
if(WIN32)
    include(tools/cmake/NorthStarFileInfo.cmake)
    northstarcpp_attach_owned_fileinfo(
        "${PROJECT_SOURCE_DIR}"
        "${PROJECT_SOURCE_DIR}/engine/northstarcpp")
    if(BUILD_TESTING AND Python3_Interpreter_FOUND)
        add_test(NAME northstarcpp_windows_fileinfo
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tools/check_windows_fileinfo.py"
                --version "${PROJECT_VERSION}.0"
                "$<TARGET_FILE:northstarcpp_portability_smoke>"
                "$<TARGET_FILE:northstarcpp_assets_directory>")
        set_tests_properties(northstarcpp_windows_fileinfo
            PROPERTIES TIMEOUT 20)
    endif()
endif()

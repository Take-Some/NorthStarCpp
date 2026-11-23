cmake_minimum_required(VERSION 3.21)
project(northstarcpp_ui_cef LANGUAGES C CXX)
# Windows x64 GNU GCC/MinGW-w64; direct C API only (no libcef_dll_wrapper).
if(NOT WIN32 OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "CEF backend requires Windows x64 GNU GCC/MinGW-w64")
endif()
# Release gates: do not silently publish the unsandboxed CPU-raster
# developer preview as a production-capable engine.ui provider.
option(NORTHSTARCPP_CEF_REQUIRE_SANDBOX
  "Require Windows CEF sandbox (blocks unsupported developer build)" OFF)
option(NORTHSTARCPP_CEF_REQUIRE_GPU_ZERO_COPY
  "Require renderer-integrated GPU shared texture output" OFF)
if(NORTHSTARCPP_CEF_REQUIRE_SANDBOX)
  message(FATAL_ERROR
    "CEF sandboxed deployment is not implemented for this GNU C API provider. "
    "This SDK does not provide a verified sandbox library/helper integration.")
endif()
if(NORTHSTARCPP_CEF_REQUIRE_GPU_ZERO_COPY)
  message(FATAL_ERROR
    "CEF GPU shared-texture interop is not connected to D3D12/Vulkan UI "
    "compositors with lifetime/fence synchronization. CPU OSR remains active.")
endif()
set(NORTHSTARCPP_CEF_ROOT "" CACHE PATH "CEF Windows x64 standard distribution")
if(NOT EXISTS "${NORTHSTARCPP_CEF_ROOT}/include/capi/cef_app_capi.h" OR NOT EXISTS "${NORTHSTARCPP_CEF_ROOT}/Release/libcef.dll")
  message(FATAL_ERROR "CEF C API headers or Release/libcef.dll missing. Set NORTHSTARCPP_CEF_ROOT.")
endif()
get_filename_component(NS_API_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../../api/include" ABSOLUTE)
add_library(northstarcpp_ui_cef SHARED cef_provider_capi.cpp)
add_executable(northstarcpp_cef_subprocess WIN32 cef_subprocess_capi.cpp)
foreach(t IN ITEMS northstarcpp_ui_cef northstarcpp_cef_subprocess)
  target_include_directories(${t} PRIVATE "${NORTHSTARCPP_CEF_ROOT}" "${NS_API_INCLUDE}")
  target_compile_definitions(${t} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX CEF_API_VERSION=CEF_API_VERSION_LAST)
  set_target_properties(${t} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/cef_runtime")
endforeach()
target_compile_features(northstarcpp_ui_cef PRIVATE cxx_std_17)
target_compile_definitions(northstarcpp_ui_cef PRIVATE NORTHSTARCPP_MODULE_BUILD)
set_target_properties(northstarcpp_ui_cef PROPERTIES PREFIX "" OUTPUT_NAME "ui_cef")
option(NORTHSTARCPP_CEF_BUILD_SMOKE "Build CEF OSR smoke" ON)
if(NORTHSTARCPP_CEF_BUILD_SMOKE)
  add_executable(northstarcpp_cef_smoke cef_smoke.cpp)
  target_include_directories(northstarcpp_cef_smoke PRIVATE "${NS_API_INCLUDE}")
  add_dependencies(northstarcpp_cef_smoke northstarcpp_ui_cef)
  set_target_properties(northstarcpp_cef_smoke PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/cef_runtime")
endif()
# Standalone interactive Win32 demonstration. It loads ui_cef.dll through
# the public NorthStarUI ABI, renders Chromium's RGBA OSR output, and relays input.
option(NORTHSTARCPP_CEF_BUILD_DEMO "Build interactive CEF engine.ui demonstration" ON)
if(NORTHSTARCPP_CEF_BUILD_DEMO)
  add_executable(northstarcpp_cef_demo cef_demo.cpp)
  target_compile_features(northstarcpp_cef_demo PRIVATE cxx_std_17)
  target_include_directories(northstarcpp_cef_demo PRIVATE "${NS_API_INCLUDE}")
  target_link_libraries(northstarcpp_cef_demo PRIVATE user32 gdi32)
  add_dependencies(northstarcpp_cef_demo northstarcpp_ui_cef northstarcpp_cef_subprocess)
  set_target_properties(northstarcpp_cef_demo PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/cef_runtime")
endif()

if(NORTHSTARCPP_CEF_BUILD_SMOKE)
  add_executable(northstarcpp_cef_multicontext_smoke cef_multicontext_smoke.cpp)
  target_include_directories(northstarcpp_cef_multicontext_smoke PRIVATE "${NS_API_INCLUDE}")
  add_dependencies(northstarcpp_cef_multicontext_smoke
      northstarcpp_ui_cef northstarcpp_cef_subprocess)
  set_target_properties(northstarcpp_cef_multicontext_smoke PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/cef_runtime")
endif()
set(NORTHSTARCPP_CEF_SHARED_UI "${CMAKE_CURRENT_SOURCE_DIR}/../../../resources/sharedAssets/ui")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/cef_runtime/assets")
foreach(asset IN ITEMS cef_provider_demo.html cef_provider_demo.css cef_controls_smoke.html)
  configure_file("${NORTHSTARCPP_CEF_SHARED_UI}/${asset}"
    "${CMAKE_BINARY_DIR}/cef_runtime/assets/${asset}" COPYONLY)
endforeach()
if(NORTHSTARCPP_CEF_BUILD_SMOKE)
  add_executable(northstarcpp_cef_html_smoke cef_html_smoke.cpp)
  target_compile_features(northstarcpp_cef_html_smoke PRIVATE cxx_std_17)
  target_include_directories(northstarcpp_cef_html_smoke PRIVATE "${NS_API_INCLUDE}")
  add_dependencies(northstarcpp_cef_html_smoke northstarcpp_ui_cef northstarcpp_cef_subprocess)
  set_target_properties(northstarcpp_cef_html_smoke PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/cef_runtime")
endif()
option(NORTHSTARCPP_CEF_STAGE_RUNTIME "Stage CEF runtime/resources" ON)
if(NORTHSTARCPP_CEF_STAGE_RUNTIME)
  if(NOT EXISTS "${NORTHSTARCPP_CEF_ROOT}/Resources")
    message(FATAL_ERROR "CEF Resources directory missing")
  endif()
  add_custom_command(TARGET northstarcpp_ui_cef POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${NORTHSTARCPP_CEF_ROOT}/Release" "$<TARGET_FILE_DIR:northstarcpp_ui_cef>"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${NORTHSTARCPP_CEF_ROOT}/Resources" "$<TARGET_FILE_DIR:northstarcpp_ui_cef>"
    VERBATIM)
endif()
option(NORTHSTARCPP_CEF_RUN_UNSANDBOXED_SMOKE "Local CEF smoke with sandbox disabled" OFF)
if(NORTHSTARCPP_CEF_BUILD_SMOKE AND NORTHSTARCPP_CEF_RUN_UNSANDBOXED_SMOKE)
  enable_testing()
  add_test(NAME northstarcpp_cef_osr COMMAND "$<TARGET_FILE:northstarcpp_cef_smoke>")
  set_tests_properties(northstarcpp_cef_osr PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:northstarcpp_cef_smoke>"
    ENVIRONMENT "NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW=1"
    TIMEOUT 45)
endif()
if(NORTHSTARCPP_CEF_BUILD_SMOKE AND NORTHSTARCPP_CEF_RUN_UNSANDBOXED_SMOKE)
  enable_testing()
  add_test(NAME northstarcpp_cef_multicontext
    COMMAND "$<TARGET_FILE:northstarcpp_cef_multicontext_smoke>")
  set_tests_properties(northstarcpp_cef_multicontext PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:northstarcpp_cef_multicontext_smoke>"
    ENVIRONMENT "NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW=1"
    TIMEOUT 45)
endif()
if(NORTHSTARCPP_CEF_BUILD_SMOKE AND NORTHSTARCPP_CEF_RUN_UNSANDBOXED_SMOKE)
  add_test(NAME northstarcpp_cef_html_css
    COMMAND "$<TARGET_FILE:northstarcpp_cef_html_smoke>")
  set_tests_properties(northstarcpp_cef_html_css PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:northstarcpp_cef_html_smoke>"
    ENVIRONMENT "NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW=1"
    TIMEOUT 45)
endif()
if(NORTHSTARCPP_CEF_BUILD_DEMO AND NORTHSTARCPP_CEF_RUN_UNSANDBOXED_SMOKE)
  enable_testing()
  add_test(NAME northstarcpp_cef_html_demo
    COMMAND "$<TARGET_FILE:northstarcpp_cef_demo>" --headless-html)
  set_tests_properties(northstarcpp_cef_html_demo PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:northstarcpp_cef_demo>"
    ENVIRONMENT "NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW=1"
    TIMEOUT 45)
  add_test(NAME northstarcpp_cef_demo_headless
    COMMAND "$<TARGET_FILE:northstarcpp_cef_demo>" --headless)
  set_tests_properties(northstarcpp_cef_demo_headless PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:northstarcpp_cef_demo>"
    ENVIRONMENT "NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW=1"
    TIMEOUT 45)
endif()


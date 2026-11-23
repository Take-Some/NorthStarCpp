cmake_minimum_required(VERSION 3.20)
project(northstar_engine_api_registry_smoke LANGUAGES CXX)
add_executable(engine_api_registry_smoke ../engine_api_registry_smoke.cpp)
target_compile_features(engine_api_registry_smoke PRIVATE cxx_std_17)
target_include_directories(engine_api_registry_smoke PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/../../engine/northstarcpp/modules/api/include")
find_package(Threads REQUIRED)
target_link_libraries(engine_api_registry_smoke PRIVATE Threads::Threads)
enable_testing()
add_test(NAME engine_api_registry_smoke COMMAND engine_api_registry_smoke)
add_executable(script_extension_host_smoke ../script_extension_host_smoke.cpp)
target_compile_features(script_extension_host_smoke PRIVATE cxx_std_17)
target_include_directories(script_extension_host_smoke PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../engine/northstarcpp/modules/api/include")
target_link_libraries(script_extension_host_smoke PRIVATE Threads::Threads)
add_test(NAME script_extension_host_smoke COMMAND script_extension_host_smoke)
set_tests_properties(script_extension_host_smoke PROPERTIES TIMEOUT 15)
add_executable(engine_api_script_bridge_smoke ../engine_api_script_bridge_smoke.cpp)
target_compile_features(engine_api_script_bridge_smoke PRIVATE cxx_std_17)
target_include_directories(engine_api_script_bridge_smoke PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/../../engine/northstarcpp/modules/api/include")
target_link_libraries(engine_api_script_bridge_smoke PRIVATE Threads::Threads)
add_test(NAME engine_api_script_bridge_smoke COMMAND engine_api_script_bridge_smoke)
add_executable(console_diagnostics_smoke ../console_diagnostics_smoke.cpp)
target_compile_features(console_diagnostics_smoke PRIVATE cxx_std_17)
add_test(NAME console_diagnostics_smoke COMMAND console_diagnostics_smoke)
add_executable(startup_report_diagnostics_smoke ../startup_report_diagnostics_smoke.cpp)
target_compile_features(startup_report_diagnostics_smoke PRIVATE cxx_std_17)
target_include_directories(startup_report_diagnostics_smoke PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/../../engine/northstarcpp/modules/shared")
add_test(NAME startup_report_diagnostics_smoke
    COMMAND startup_report_diagnostics_smoke)
set_tests_properties(engine_api_registry_smoke engine_api_script_bridge_smoke
    PROPERTIES TIMEOUT 15)
# Isolated Qt Core tests do not require NSP asset packaging or a GUI window.
find_package(Qt6 COMPONENTS Core QUIET
    HINTS "C:/msys64/mingw64")
if(TARGET Qt6::Core)
    add_executable(editor_scene_api_thread_smoke
        ../editor_scene_api_thread_smoke.cpp
        ../../engine/northstarcpp/modules/editor/qt_editor_scene_api.cpp)
    target_include_directories(editor_scene_api_thread_smoke PRIVATE
        "../../engine/northstarcpp/modules/editor"
        "../../engine/northstarcpp/modules/api/include")
    target_link_libraries(editor_scene_api_thread_smoke
        PRIVATE Qt6::Core Threads::Threads)
    target_compile_features(editor_scene_api_thread_smoke PRIVATE cxx_std_17)
    add_test(NAME editor_scene_api_thread_smoke
        COMMAND editor_scene_api_thread_smoke)
    set_tests_properties(editor_scene_api_thread_smoke PROPERTIES TIMEOUT 15)
endif()
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME console_diagnostics_output_smoke
        COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/../console_diagnostics_output_smoke.py"
                "$<TARGET_FILE:console_diagnostics_smoke>")
    set_tests_properties(console_diagnostics_output_smoke PROPERTIES TIMEOUT 15)
    add_test(NAME engine_api_script_contracts_generated
        COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/dev/generate_engine_api_script_contracts.py"
                --check)
    set_tests_properties(engine_api_script_contracts_generated PROPERTIES TIMEOUT 15)
endif()

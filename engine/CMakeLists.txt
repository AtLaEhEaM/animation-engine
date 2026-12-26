# Module rule: core depends on nothing, compile and rig on core, render and audio on those, export on both,
# registry on export, rpc on registry.
# Nothing depends on cli, and SDL is used only by cli/preview_window.cpp and render/gpu_device.cpp.
set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated")

file(GLOB schema_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/schemas/*.schema.json")
add_custom_command(
  OUTPUT "${generated}/embedded_schemas.cpp"
  COMMAND ${CMAKE_COMMAND} -DSCHEMA_DIR=${PROJECT_SOURCE_DIR}/schemas -DOUTPUT=${generated}/embedded_schemas.cpp
          -P ${PROJECT_SOURCE_DIR}/cmake/embed_schemas.cmake
  DEPENDS ${schema_files} "${PROJECT_SOURCE_DIR}/cmake/embed_schemas.cmake"
  VERBATIM)
add_custom_target(build_id
  COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR} -DOUTPUT=${generated}/build_id.h -P ${PROJECT_SOURCE_DIR}/cmake/build_id.cmake
  BYPRODUCTS "${generated}/build_id.h"
  VERBATIM)

add_library(ae_options INTERFACE)
target_include_directories(ae_options INTERFACE src)
if(MSVC)
  target_compile_options(ae_options INTERFACE /W4 /WX /utf-8 /permissive-)
  target_compile_definitions(ae_options INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(ae_options INTERFACE -Wall -Wextra -Wpedantic -Werror)
endif()

if(AE_SANITIZE)
  # Only our own code: instrumenting Blend2D as well makes builds several times slower.
  target_compile_options(ae_options INTERFACE -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -Wno-maybe-uninitialized)
  target_link_options(ae_options INTERFACE -fsanitize=address,undefined)
endif()

find_package(Threads REQUIRED)

add_library(ae_core STATIC src/core/clock.cpp src/core/codes.cpp src/core/diagnostics.cpp src/core/easing.cpp src/core/files.cpp src/core/font_metrics.cpp src/core/hash.cpp src/core/json_doc.cpp src/core/math.cpp src/core/schema.cpp src/core/zip.cpp)
target_include_directories(ae_core SYSTEM PRIVATE "${xxhash_SOURCE_DIR}")
target_link_libraries(ae_core PUBLIC ae_options nlohmann_json::nlohmann_json)

add_library(ae_compile STATIC src/compile/animation.cpp src/compile/camera.cpp src/compile/catalog.cpp src/compile/layout_check.cpp src/compile/library.cpp src/compile/project.cpp src/compile/scene.cpp src/compile/speech.cpp src/compile/svg_path.cpp src/compile/tracks.cpp
  src/visuals/backdrop.cpp src/visuals/chart.cpp src/visuals/code.cpp src/visuals/component.cpp src/visuals/data.cpp src/visuals/diagram.cpp src/visuals/gauge.cpp src/visuals/graph.cpp src/visuals/math.cpp src/visuals/memory.cpp src/visuals/sketch.cpp
  src/rig/face.cpp src/rig/ink.cpp src/rig/outfit.cpp src/rig/plan.cpp src/rig/pose.cpp src/rig/rig.cpp
  "${generated}/embedded_schemas.cpp")
target_link_libraries(ae_compile PUBLIC ae_core)

add_library(ae_render STATIC src/render/compare.cpp src/render/cpu_canvas.cpp src/render/gpu_canvas.cpp src/render/gpu_device.cpp src/render/grey.cpp src/render/renderer.cpp src/render/resources.cpp src/render/text_layout.cpp)
target_link_libraries(ae_render PUBLIC ae_compile blend2d::blend2d Threads::Threads PRIVATE SDL3::SDL3-static)

# Third-party decoders, without our warnings and undefined behaviour checks.
add_library(ae_decoders STATIC src/audio/decoders.c)
target_include_directories(ae_decoders SYSTEM PUBLIC "${miniaudio_SOURCE_DIR}")
if(UNIX)
  target_link_libraries(ae_decoders PUBLIC m ${CMAKE_DL_LIBS} Threads::Threads)
endif()

add_library(ae_audio STATIC src/audio/loudness.cpp src/audio/mix.cpp src/audio/sound.cpp)
target_link_libraries(ae_audio PUBLIC ae_compile PRIVATE ae_decoders)

add_library(ae_export STATIC src/export/ffmpeg.cpp src/export/process.cpp src/export/render_job.cpp src/export/subtitles.cpp)
target_link_libraries(ae_export PUBLIC ae_audio ae_render)

add_library(ae_registry STATIC src/registry/common.cpp src/registry/discovery.cpp src/registry/operations.cpp src/registry/projects.cpp)
add_dependencies(ae_registry build_id)
target_include_directories(ae_registry PRIVATE "${generated}")
target_compile_definitions(ae_registry PRIVATE AE_VERSION="${PROJECT_VERSION}")
target_link_libraries(ae_registry PUBLIC ae_export)

add_library(ae_rpc STATIC src/rpc/serve.cpp)
target_link_libraries(ae_rpc PUBLIC ae_registry)

add_executable(animator src/cli/command_line.cpp src/cli/main.cpp src/cli/preview_window.cpp)
target_link_libraries(animator PRIVATE ae_rpc CLI11::CLI11 SDL3::SDL3-static)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  set_target_properties(animator PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/bin")
endif()

add_executable(engine_tests tests/animation_test.cpp tests/audio_test.cpp tests/character_test.cpp tests/conformance_test.cpp tests/core_test.cpp tests/export_test.cpp tests/fuzz_test.cpp tests/golden_test.cpp tests/gpu_test.cpp tests/registry_test.cpp tests/scene_test.cpp tests/schema_test.cpp tests/visuals_test.cpp)
target_compile_definitions(engine_tests PRIVATE AE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(engine_tests PRIVATE ae_registry Catch2::Catch2WithMain)

if(WIN32)
  # The Windows default of 1 MB is too close to what deeply nested input can use.
  foreach(target animator engine_tests)
    target_link_options(${target} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/STACK:8388608,-Wl$<COMMA>--stack$<COMMA>8388608>)
  endforeach()
endif()

include(Catch)
catch_discover_tests(engine_tests DISCOVERY_MODE PRE_TEST)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME cli COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_test.py" $<TARGET_FILE:animator>)
  add_test(NAME serve COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/serve_test.py" $<TARGET_FILE:animator>)
  add_test(NAME mcp COMMAND ${Python3_EXECUTABLE} "${PROJECT_SOURCE_DIR}/orchestrator/tests/mcp_test.py" $<TARGET_FILE:animator>)
  add_test(NAME orchestrator COMMAND ${Python3_EXECUTABLE} "${PROJECT_SOURCE_DIR}/orchestrator/tests/units_test.py")
  add_test(NAME pipeline COMMAND ${Python3_EXECUTABLE} "${PROJECT_SOURCE_DIR}/orchestrator/tests/pipeline_test.py" $<TARGET_FILE:animator>)
  add_test(NAME docs COMMAND ${Python3_EXECUTABLE} "${PROJECT_SOURCE_DIR}/tools/check_docs.py" $<TARGET_FILE:animator>)
  add_test(NAME render COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/render_test.py" $<TARGET_FILE:animator>)
endif()

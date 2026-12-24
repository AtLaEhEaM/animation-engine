cmake_minimum_required(VERSION 3.28)
project(animation_engine VERSION 0.1.0 LANGUAGES C CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
  message(FATAL_ERROR "Build in a separate folder: cmake --preset windows (or linux)")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(BUILD_SHARED_LIBS OFF)
# One self-contained animator.exe, with no Visual C++ redistributable to install.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Determinism rule 2 (SPEC.md section 3). This applies to the libraries as well.
if(MSVC)
  add_compile_options(/fp:precise)
else()
  add_compile_options(-ffp-contract=off)
endif()

option(AE_SANITIZE "Build the engine with address and undefined behaviour sanitizers (GCC/Clang)" OFF)

include(cmake/dependencies.cmake)
enable_testing()
add_subdirectory(engine)

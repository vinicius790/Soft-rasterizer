cmake_minimum_required(VERSION 3.16)
project(soft_raster VERSION 10.0.0 LANGUAGES CXX)

include(CTest)
include(CMakePackageConfigHelpers)
include(GenerateExportHeader)
find_package(Threads REQUIRED)

option(RASTER_ENABLE_WARNINGS "Enable strict compiler warnings" ON)
option(RASTER_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(RASTER_ENABLE_THREAD_SANITIZER "Enable ThreadSanitizer (separate from ASan/UBSan)" OFF)
option(RASTER_BUILD_DEMO "Build the basic sample renderer" ON)
option(RASTER_BUILD_BENCHMARKS "Build the dependency-free CPU renderer benchmark" OFF)
option(RASTER_BUILD_FUZZERS "Build libFuzzer OBJ, JSON and image targets (Clang only)" OFF)
option(RASTER_BUILD_ASSET_TOOLS "Build offline mesh asset tools" ON)
option(RASTER_BUILD_EXAMPLES "Build the extended PBR example" ON)
option(RASTER_BUILD_VIEWER "Build optional SDL3 interactive viewer" OFF)
option(RASTER_MESHOPTIMIZER_FETCHCONTENT "Allow fetching pinned meshoptimizer when no package is installed" OFF)
option(RASTER_ENABLE_MESHOPTIMIZER "Enable optional meshoptimizer mesh preprocessing" OFF)
option(RASTER_ENABLE_CLANG_TIDY "Run clang-tidy during compilation (Clang/GCC only)" OFF)

if(RASTER_ENABLE_SANITIZERS AND RASTER_ENABLE_THREAD_SANITIZER)
  message(FATAL_ERROR "RASTER_ENABLE_SANITIZERS and RASTER_ENABLE_THREAD_SANITIZER are mutually exclusive")
endif()

if(RASTER_ENABLE_CLANG_TIDY)
  find_program(RASTER_CLANG_TIDY_EXE NAMES clang-tidy REQUIRED)
  set(CMAKE_CXX_CLANG_TIDY "${RASTER_CLANG_TIDY_EXE}")
endif()

add_library(raster_core
  src/framebuffer.cpp
  src/texture.cpp
  src/mesh.cpp
  src/gltf.cpp
  src/obj.cpp
  src/mesh_tools.cpp
  src/camera.cpp
  src/material.cpp
  src/scene.cpp
  src/pipeline.cpp
  src/clip.cpp
  src/shadow.cpp
  third_party/stb_impl.cpp
)
add_library(raster::core ALIAS raster_core)
set_target_properties(raster_core PROPERTIES EXPORT_NAME core)

generate_export_header(raster_core
  EXPORT_FILE_NAME "${CMAKE_CURRENT_BINARY_DIR}/generated/raster/export.hpp"
  EXPORT_MACRO_NAME RASTER_API
  STATIC_DEFINE RASTER_STATIC
)

target_compile_features(raster_core PUBLIC cxx_std_17)
target_include_directories(raster_core PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)
target_include_directories(raster_core SYSTEM PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
)
target_link_libraries(raster_core PUBLIC Threads::Threads)

if(NOT BUILD_SHARED_LIBS)
  target_compile_definitions(raster_core PUBLIC RASTER_STATIC)
endif()

# Optional, pinned mesh optimization dependency.
if(RASTER_ENABLE_MESHOPTIMIZER)
  find_package(meshoptimizer 1.3 CONFIG QUIET)
  if(NOT TARGET meshoptimizer::meshoptimizer)
    if(NOT RASTER_MESHOPTIMIZER_FETCHCONTENT)
      message(FATAL_ERROR "RASTER_ENABLE_MESHOPTIMIZER=ON requires meshoptimizer >=1.3; install its CMake package or set RASTER_MESHOPTIMIZER_FETCHCONTENT=ON")
    endif()
    include(FetchContent)
    set(MESHOPT_BUILD_DEMO OFF CACHE BOOL "" FORCE)
    set(MESHOPT_BUILD_GLTFPACK OFF CACHE BOOL "" FORCE)
    set(MESHOPT_INSTALL ON CACHE BOOL "" FORCE)
    FetchContent_Declare(meshoptimizer
      GIT_REPOSITORY https://github.com/zeux/meshoptimizer.git
      GIT_TAG 9e1f07b159d3cb777f1c67ed31fc11fd117986f4
      GIT_SHALLOW FALSE
    )
    FetchContent_MakeAvailable(meshoptimizer)
    if(TARGET meshoptimizer AND NOT TARGET meshoptimizer::meshoptimizer)
      add_library(meshoptimizer::meshoptimizer ALIAS meshoptimizer)
    endif()
  endif()
  if(NOT TARGET meshoptimizer::meshoptimizer)
    message(FATAL_ERROR "meshoptimizer was requested but no compatible target was found")
  endif()
  target_sources(raster_core PRIVATE src/mesh_optimization.cpp)
  target_link_libraries(raster_core PRIVATE meshoptimizer::meshoptimizer)
  target_compile_definitions(raster_core PUBLIC RASTER_HAS_MESHOPTIMIZER=1)
endif()

if(RASTER_ENABLE_WARNINGS)
  if(MSVC)
    target_compile_options(raster_core PRIVATE /W4 /permissive-)
  elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(raster_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
  endif()
endif()

# Third-party implementation code is intentionally excluded from first-party warnings.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
  set_source_files_properties(third_party/stb_impl.cpp PROPERTIES COMPILE_OPTIONS "-w")
elseif(MSVC)
  set_source_files_properties(third_party/stb_impl.cpp PROPERTIES COMPILE_OPTIONS "/w")
endif()

if(RASTER_ENABLE_SANITIZERS)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(raster_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(raster_core PUBLIC -fsanitize=address,undefined)
  else()
    message(FATAL_ERROR "RASTER_ENABLE_SANITIZERS requires GCC or Clang")
  endif()
endif()

if(RASTER_ENABLE_THREAD_SANITIZER)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(raster_core PUBLIC -fsanitize=thread -fno-omit-frame-pointer)
    target_link_options(raster_core PUBLIC -fsanitize=thread)
  else()
    message(FATAL_ERROR "RASTER_ENABLE_THREAD_SANITIZER requires GCC or Clang")
  endif()
endif()

function(raster_enable_target_warnings target)
  if(NOT RASTER_ENABLE_WARNINGS)
    return()
  endif()
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive-)
  elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
  endif()
endfunction()

# Keep build graph definitions close to their corresponding source directories.
if(RASTER_BUILD_DEMO OR RASTER_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()
if(RASTER_BUILD_BENCHMARKS OR RASTER_BUILD_ASSET_TOOLS OR RASTER_BUILD_VIEWER)
  add_subdirectory(tools)
endif()
if(BUILD_TESTING OR RASTER_BUILD_FUZZERS)
  add_subdirectory(tests)
endif()

# Install the public API, assets, and reference docs alongside the CMake package.
install(TARGETS raster_core EXPORT raster_core_targets
  ARCHIVE DESTINATION lib
  LIBRARY DESTINATION lib
  RUNTIME DESTINATION bin
)
install(DIRECTORY include/ DESTINATION include)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/generated/raster/export.hpp" DESTINATION include/raster)
install(DIRECTORY assets/ DESTINATION share/soft_raster/assets)
install(DIRECTORY docs/ DESTINATION share/soft_raster/docs)
install(FILES README.md CHANGELOG.md LICENSE THIRD_PARTY_NOTICES.md sbom.cdx.json DESTINATION share/soft_raster)
install(EXPORT raster_core_targets NAMESPACE raster:: DESTINATION lib/cmake/soft_raster)

set(RASTER_ENABLE_MESHOPTIMIZER_CONFIG ${RASTER_ENABLE_MESHOPTIMIZER})
configure_package_config_file(
  cmake/soft_rasterConfig.cmake.in
  "${CMAKE_CURRENT_BINARY_DIR}/soft_rasterConfig.cmake"
  INSTALL_DESTINATION lib/cmake/soft_raster
)
write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/soft_rasterConfigVersion.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/soft_rasterConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/soft_rasterConfigVersion.cmake"
  DESTINATION lib/cmake/soft_raster
)

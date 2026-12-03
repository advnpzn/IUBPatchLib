cmake_minimum_required(VERSION 3.20)
project(IUBPatchLib VERSION 0.4.0 LANGUAGES CXX)

include(GNUInstallDirs)
set(IUB_TOP_LEVEL OFF)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  set(IUB_TOP_LEVEL ON)
  set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
  if(WIN32)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  endif()
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

set(IUBPATCH_VERSION_MAJOR ${PROJECT_VERSION_MAJOR})
set(IUBPATCH_VERSION_MINOR ${PROJECT_VERSION_MINOR})
set(IUBPATCH_VERSION_PATCH ${PROJECT_VERSION_PATCH})

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/include/iubpatch/version.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/include/iubpatch/version.h"
    @ONLY
)

option(BUILD_SHARED_LIBS "Build shared libraries" ON)
option(BUILD_STATIC_LIBS "Build static libraries" ON)
option(IUB_ENABLE_SIMD "Enable runtime-dispatched CRC acceleration" ON)
option(IUB_ENABLE_MMAP "Enable mmap support" ON)
option(BUILD_EXAMPLES "Build examples" OFF)
option(BUILD_TESTS "Build tests" ${IUB_TOP_LEVEL})
option(BUILD_BENCHMARKS "Build benchmarks" OFF)
option(BUILD_TOOLS "Build command-line tools" ${IUB_TOP_LEVEL})

find_package(Threads REQUIRED)
add_subdirectory(src)

if(BUILD_TOOLS)
  add_subdirectory(tools)
endif()

if(BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()

if(BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(BUILD_BENCHMARKS)
  add_subdirectory(bench)
endif()

include(ExportIUB)
add_subdirectory(packaging)

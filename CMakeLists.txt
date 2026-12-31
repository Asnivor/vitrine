# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

cmake_minimum_required(VERSION 3.28)

project(Vitrine
  VERSION 0.2.0
  DESCRIPTION "Cross-platform multi-system emulator"
  LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# Vitrine does not use C++20 modules. Without this, CMake scans every source for module
# dependencies, which needs clang-scan-deps on Clang and slows every build.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# A multiply and an add stay two roundings everywhere: Clang joins them on ARM64 and GCC wherever the processor can, and
# the sound of a movie then differs from one computer to the next. MSVC's /fp:precise already keeps them apart.
if(NOT MSVC)
  add_compile_options(-ffp-contract=off)
endif()

# Ninja links one program at a time: each takes gigabytes, and several at once have run a 16 GB machine out of memory.
set_property(GLOBAL APPEND PROPERTY JOB_POOLS vitrine_link=1)
set(CMAKE_JOB_POOL_LINK vitrine_link)

option(VITRINE_BUILD_TESTS "Build the test suite" ON)
option(VITRINE_BUILD_GUI "Build the vitrine GUI (needs the vcpkg 'gui' feature)" ON)
option(VITRINE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(VitrineTargetDefaults)

add_subdirectory(external)
add_subdirectory(src)
include(VitrinePackaging)

if(VITRINE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

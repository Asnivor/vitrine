# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

set(VITRINE_BUILD_ID "" CACHE STRING "The build's name, shown by the programs (set by CI's dev builds)")
configure_file(version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/common/version.h" @ONLY)

add_library(vitrine_common STATIC
  compress.cpp
  compress.h
  crc32.h
  hash.cpp
  hash.h
  long_path.cpp
  long_path.h
  md5.cpp
  md5.h
  sha1.cpp
  sha1.h
  sha256.cpp
  sha256.h
  rational.h
  xz.cpp
  xz.h
  zip_reader.cpp
  zip_reader.h
  version.h.in)
add_library(vitrine::common ALIAS vitrine_common)

target_include_directories(vitrine_common PUBLIC
  "${PROJECT_SOURCE_DIR}/src"
  "${CMAKE_CURRENT_BINARY_DIR}/generated")

find_package(miniz CONFIG REQUIRED)
target_link_libraries(vitrine_common PRIVATE miniz::miniz)

vitrine_target_defaults(vitrine_common)

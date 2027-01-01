# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

configure_file(version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/common/version.h" @ONLY)

# At every build, as the commit changes without a new configuration. The file is only written when it says something new.
add_custom_target(vitrine_full_version
  COMMAND "${CMAKE_COMMAND}" -DVERSION=${PROJECT_VERSION} "-DSOURCE=${PROJECT_SOURCE_DIR}"
    "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/generated/common/full_version.h"
    -P "${PROJECT_SOURCE_DIR}/cmake/VitrineBuildVersion.cmake"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/generated/common/full_version.h"
  COMMENT "The version of this build" VERBATIM)

add_library(vitrine_common STATIC
  archive_reader.cpp
  archive_reader.h
  compress.cpp
  compress.h
  checksums.cpp
  checksums.h
  crc32.h
  flac.cpp
  flac.h
  hash.cpp
  hash.h
  legal.cpp
  legal.h
  long_path.cpp
  long_path.h
  hash_blocks.h
  md5.cpp
  md5.h
  sha1.cpp
  sha1.h
  sha256.cpp
  sha256.h
  ordered_worker.h
  rational.h
  png_reader.cpp
  png_reader.h
  recording_file.cpp
  recording_file.h
  xz.cpp
  xz.h
  zip_reader.cpp
  zip_reader.h
  version.cpp
  version.h.in)
add_library(vitrine::common ALIAS vitrine_common)
add_dependencies(vitrine_common vitrine_full_version)

target_include_directories(vitrine_common PUBLIC
  "${PROJECT_SOURCE_DIR}/src"
  "${CMAKE_CURRENT_BINARY_DIR}/generated")

find_package(miniz CONFIG REQUIRED)
find_package(LibArchive REQUIRED)
target_link_libraries(vitrine_common PRIVATE miniz::miniz LibArchive::LibArchive)

vitrine_target_defaults(vitrine_common)

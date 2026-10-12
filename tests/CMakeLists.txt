# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

find_package(Catch2 3 CONFIG REQUIRED)
include(Catch)

add_executable(vitrine_tests
  unit/common/hash_tests.cpp
  unit/common/rational_tests.cpp)
target_link_libraries(vitrine_tests PRIVATE vitrine::common Catch2::Catch2WithMain)
vitrine_target_defaults(vitrine_tests)

catch_discover_tests(vitrine_tests)

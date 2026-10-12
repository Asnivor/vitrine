# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# Shared hardware, by function then component (cpu/z80, sound/ay3891x, storage/tape/...). Each
# component folder holds its sources, its tests (tests/, built into vitrine_tests) and a README
# naming where it came from.

add_library(vitrine_devices STATIC
  cpu/z80/z80.h
  sound/ay3891x/ay3891x.cpp
  sound/ay3891x/ay3891x.h
  sound/beeper/one_bit_beeper.h
  sound/synth/band_limited_synth.cpp
  sound/synth/band_limited_synth.h)
add_library(vitrine::devices ALIAS vitrine_devices)
target_link_libraries(vitrine_devices PUBLIC vitrine::emu)
vitrine_target_defaults(vitrine_devices)

# Test sources, collected by tests/CMakeLists.txt.
set(VITRINE_DEVICE_TESTS
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_fuse_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_exerciser_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/tests/sound_tests.cpp
  PARENT_SCOPE)

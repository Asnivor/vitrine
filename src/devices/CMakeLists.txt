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
  sound/synth/band_limited_synth.h
  storage/tape/deck/tape_deck.cpp
  storage/tape/deck/tape_deck.h
  storage/tape/formats/csw/csw_format.cpp
  storage/tape/formats/pzx/pzx_format.cpp
  storage/tape/formats/tap/tap_format.cpp
  storage/tape/formats/tape_formats.cpp
  storage/tape/formats/tape_formats.h
  storage/tape/formats/tzx/tzx_format.cpp
  storage/tape/formats/wav/wav_format.cpp
  storage/tape/tape_block.cpp
  storage/tape/tape_block.h)
add_library(vitrine::devices ALIAS vitrine_devices)
find_package(miniz CONFIG REQUIRED)
target_link_libraries(vitrine_devices PUBLIC vitrine::emu PRIVATE miniz::miniz)
vitrine_target_defaults(vitrine_devices)

# Test sources, collected by tests/CMakeLists.txt.
set(VITRINE_DEVICE_TESTS
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_fuse_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_exerciser_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/tests/sound_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/tape_tests.cpp
  PARENT_SCOPE)

# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# Shared hardware, by function then component (cpu/z80, sound/ay3891x, storage/tape/...). Each
# component folder holds its sources, its tests (tests/, built into vitrine_tests) and a README
# naming where it came from.

add_library(vitrine_devices STATIC
  cpu/m6502/m6502.h
  cpu/m6502/m6502_cmos.inl
  cpu/m6502/m6502_disassembler.cpp
  cpu/m6502/m6502_disassembler.h
  cpu/m6502/m6502_nmos.inl
  cpu/z80/z80.h
  cpu/z80/z80_disassembler.cpp
  cpu/z80/z80_disassembler.h
  io/mc6850/mc6850.cpp
  io/mc6850/mc6850.h
  io/ppi8255/ppi8255.h
  io/upd7002/upd7002.h
  io/via6522/via6522.cpp
  io/via6522/via6522.h
  logic/pal16l8/pal16l8.h
  io/tube/tube_ula.cpp
  io/tube/tube_ula.h
  nvram/pcd8572/pcd8572.cpp
  nvram/pcd8572/pcd8572.h
  rtc/mc146818/mc146818.cpp
  rtc/mc146818/mc146818.h
  sound/ay3891x/ay3891x.cpp
  sound/ay3891x/ay3891x.h
  sound/saa1099/saa1099.cpp
  sound/saa1099/saa1099.h
  sound/reverb/freeverb.cpp
  sound/reverb/freeverb.h
  sound/sn76489/sn76489.cpp
  sound/sn76489/sn76489.h
  sound/sp0256/sp0256.cpp
  sound/sp0256/sp0256.h
  sound/beeper/one_bit_beeper.h
  sound/synth/band_limited_synth.cpp
  sound/synth/band_limited_synth.h
  storage/floppy/analysis/disk_info.cpp
  storage/floppy/analysis/disk_info.h
  storage/floppy/analysis/disk_protection.cpp
  storage/floppy/analysis/disk_protection.h
  storage/floppy/filesystems/cpm/cpm_volume.cpp
  storage/floppy/filesystems/cpm/cpm_volume.h
  storage/floppy/filesystems/plus3dos/plus3dos.cpp
  storage/floppy/filesystems/plus3dos/plus3dos.h
  storage/floppy/controllers/fdc_host.h
  storage/floppy/controllers/upd765/upd765.cpp
  storage/floppy/controllers/upd765/upd765.h
  storage/floppy/controllers/wd1793/wd1793.cpp
  storage/floppy/controllers/wd1793/wd1793.h
  storage/floppy/controllers/i8271/i8271.cpp
  storage/floppy/controllers/i8271/i8271.h
  storage/floppy/controllers/wd1772/wd1772.cpp
  storage/floppy/controllers/wd1772/wd1772.h
  storage/floppy/drives/floppy_drive.cpp
  storage/floppy/drives/floppy_drive.h
  storage/floppy/formats/acorn/acorn_formats.cpp
  storage/floppy/formats/acorn/acorn_formats.h
  storage/floppy/formats/disk_formats.h
  storage/floppy/formats/dsk/dsk_format.cpp
  storage/floppy/formats/ct_raw/ct_raw_format.cpp
  storage/floppy/formats/flux/flux_tools.cpp
  storage/floppy/formats/flux/flux_tools.h
  storage/floppy/formats/hfe/hfe_format.cpp
  storage/floppy/formats/hxc_stream/hxc_stream_format.cpp
  storage/floppy/formats/ipf/ipf_format.cpp
  storage/floppy/formats/kryoflux/kryoflux_format.cpp
  storage/floppy/formats/scp/scp_format.cpp
  storage/floppy/formats/sector_formats.cpp
  storage/floppy/formats/sam/sam_formats.cpp
  storage/floppy/formats/sam/sam_formats.h
  storage/floppy/formats/td0/td0_format.cpp
  storage/floppy/media/flux_disk.cpp
  storage/floppy/media/flux_disk.h
  storage/floppy/media/fm_format.cpp
  storage/floppy/media/fm_format.h
  storage/floppy/media/mfm_format.cpp
  storage/floppy/media/mfm_format.h
  storage/tape/deck/tape_deck.cpp
  storage/tape/deck/tape_deck.h
  storage/tape/formats/csw/csw_format.cpp
  storage/tape/formats/pzx/pzx_format.cpp
  storage/tape/formats/tap/tap_format.cpp
  storage/tape/formats/tape_formats.cpp
  storage/tape/formats/tape_formats.h
  storage/tape/formats/tzx/tzx_format.cpp
  storage/tape/formats/uef/uef_format.cpp
  storage/tape/formats/wav/wav_format.cpp
  storage/tape/tape_block.cpp
  storage/tape/tape_block.h
  video/crt_monitor/crt_monitor.cpp
  video/crt_monitor/crt_monitor.h
  video/crtc6845/crtc6845.h
  video/crtc6845/crtc6845.inl
  video/saa5050/saa5050.cpp
  video/saa5050/saa5050.h
  video/saa5050/saa5050_font.inl)
add_library(vitrine::devices ALIAS vitrine_devices)
find_package(miniz CONFIG REQUIRED)
target_link_libraries(vitrine_devices PUBLIC vitrine::emu PRIVATE miniz::miniz)
vitrine_target_defaults(vitrine_devices)

# Test sources, collected by tests/CMakeLists.txt.
set(VITRINE_DEVICE_TESTS
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m6502/tests/m6502_harte_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m6502/tests/m6502_program_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/via6522/tests/via6522_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_fuse_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_exerciser_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_disassembler_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/tests/sound_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/saa1099/tests/saa1099_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/sn76489/tests/sn76489_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/disk_protection_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/floppy_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/sam_format_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/acorn_format_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/nvram/pcd8572/tests/pcd8572_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/tube/tests/tube_ula_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/flux_format_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/wd1793_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/wd1772_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/upd765_command_set_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/upd765_fdc_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/crtc6845/tests/crtc6845_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/crtc6845/tests/crtc6845_counting_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/crt_monitor/tests/crt_monitor_tests.cpp
  PARENT_SCOPE)

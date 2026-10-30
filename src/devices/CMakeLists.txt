# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# Shared hardware, by function then component (cpu/z80, sound/ay3891x, storage/tape/...). Each
# component folder holds its sources, its tests (tests/, built into vitrine_tests) and a README
# naming where it came from.

add_library(vitrine_devices STATIC
  cpu/m6502/m6502.h
  cpu/m6502/m6510_port.h
  cpu/m6502/m6502_cmos.inl
  cpu/m6502/m6502_disassembler.cpp
  cpu/m6502/m6502_disassembler.h
  cpu/m6502/m6502_nmos.inl
  cpu/z80/z80.h
  cpu/z80/z80_disassembler.cpp
  cpu/z80/z80_disassembler.h
  io/cia6526/cia6526.cpp
  io/cia6526/cia6526.h
  io/mc6850/mc6850.cpp
  io/mc6850/mc6850.h
  io/ppi8255/ppi8255.h
  io/upd7002/upd7002.h
  io/via6522/via6522.cpp
  io/via6522/via6522.h
  logic/pal16l8/pal16l8.h
  io/tube/tube_ula.cpp
  io/tube/tube_ula.h
  sound/dac/dac8.h
  nvram/am29f040/am29f040.cpp
  nvram/am29f040/am29f040.h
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
  storage/floppy/analysis/gcr_disk_info.cpp
  storage/floppy/analysis/gcr_disk_info.h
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
  storage/floppy/formats/d81/d81.cpp
  storage/floppy/formats/d81/d81.h
  storage/floppy/formats/nib/nib.cpp
  storage/floppy/formats/nib/nib.h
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
  storage/tape/formats/c64tap/c64tap_format.cpp
  storage/floppy/media/gcr_disk.cpp
  storage/floppy/media/gcr_disk.h
  storage/drives/cbm1541/cbm1541.cpp
  storage/drives/cbm1541/cbm1541.h
  storage/drives/cbm1541/gcr_head.cpp
  storage/drives/cbm1541/gcr_head.h
  storage/drives/cbm1571/cbm1571.cpp
  storage/drives/cbm1571/cbm1571.h
  storage/drives/cbm1581/cbm1581.cpp
  storage/drives/cbm1581/cbm1581.h
  storage/tape/formats/c64tap/cbm_tape.cpp
  storage/tape/formats/c64tap/cbm_tape.h
  storage/tape/formats/wav/wav_format.cpp
  storage/tape/tape_block.cpp
  storage/tape/tape_block.h
  video/crt_monitor/crt_monitor.cpp
  video/crt_monitor/crt_monitor.h
  video/crtc6845/crtc6845.h
  video/crtc6845/crtc6845.inl
  video/saa5050/saa5050.cpp
  video/saa5050/saa5050.h
  video/saa5050/saa5050_font.inl
  video/tv_decoder/tv_decoder.cpp
  video/tv_decoder/tv_decoder.h
  video/vic2/vic2.cpp
  video/vic2/vic2.h
  video/vic2/vic2_palette.cpp
  video/vic2/vic2_palette.h)
add_library(vitrine::devices ALIAS vitrine_devices)
find_package(miniz CONFIG REQUIRED)
target_link_libraries(vitrine_devices PUBLIC vitrine::emu PRIVATE miniz::miniz)
vitrine_target_defaults(vitrine_devices)

# The SID: libresidfp's emulation (sound/sid/residfp, ported) and Vitrine's wrapper (sound/sid/sid.*). A
# target of its own, built at the compiler's default warning level: the ported code keeps upstream's style,
# and vitrine_target_defaults is for Vitrine's own code. Only the wrapper's header is seen outside it.
add_library(vitrine_sid STATIC
  sound/sid/sid.cpp
  sound/sid/sid.h
  sound/sid/residfp/Dac.cpp
  sound/sid/residfp/Dac.h
  sound/sid/residfp/EnvelopeGenerator.cpp
  sound/sid/residfp/EnvelopeGenerator.h
  sound/sid/residfp/ExternalFilter.cpp
  sound/sid/residfp/ExternalFilter.h
  sound/sid/residfp/Filter.cpp
  sound/sid/residfp/Filter.h
  sound/sid/residfp/Filter6581.cpp
  sound/sid/residfp/Filter6581.h
  sound/sid/residfp/Filter8580.cpp
  sound/sid/residfp/Filter8580.h
  sound/sid/residfp/FilterModelConfig.cpp
  sound/sid/residfp/FilterModelConfig.h
  sound/sid/residfp/FilterModelConfig6581.cpp
  sound/sid/residfp/FilterModelConfig6581.h
  sound/sid/residfp/FilterModelConfig8580.cpp
  sound/sid/residfp/FilterModelConfig8580.h
  sound/sid/residfp/Integrator.h
  sound/sid/residfp/Integrator6581.cpp
  sound/sid/residfp/Integrator6581.h
  sound/sid/residfp/Integrator8580.cpp
  sound/sid/residfp/Integrator8580.h
  sound/sid/residfp/Limiter.h
  sound/sid/residfp/Noise.h
  sound/sid/residfp/OpAmp.cpp
  sound/sid/residfp/OpAmp.h
  sound/sid/residfp/SID.cpp
  sound/sid/residfp/SID.h
  sound/sid/residfp/Spline.cpp
  sound/sid/residfp/Spline.h
  sound/sid/residfp/State.cpp
  sound/sid/residfp/State.h
  sound/sid/residfp/Voice.h
  sound/sid/residfp/WaveformCalculator.cpp
  sound/sid/residfp/WaveformCalculator.h
  sound/sid/residfp/WaveformGenerator.cpp
  sound/sid/residfp/WaveformGenerator.h
  sound/sid/residfp/array.h
  sound/sid/residfp/resample/PassThrough.h
  sound/sid/residfp/resample/Resampler.h
  sound/sid/residfp/resample/SincResampler.cpp
  sound/sid/residfp/resample/SincResampler.h
  sound/sid/residfp/resample/TwoPassSincResampler.h
  sound/sid/residfp/resample/ZeroOrderResampler.h
  sound/sid/residfp/residfp_defs.h
  sound/sid/residfp/siddefs-fp.h
  sound/sid/residfp/state_sync.cpp
)
target_compile_features(vitrine_sid PUBLIC cxx_std_20)
if(MSVC)
  target_compile_options(vitrine_sid PRIVATE /utf-8 /Zc:__cplusplus /permissive-)
  target_compile_definitions(vitrine_sid PRIVATE NOMINMAX _USE_MATH_DEFINES)
endif()
target_link_libraries(vitrine_sid PUBLIC vitrine::emu)
target_link_libraries(vitrine_devices PUBLIC vitrine_sid)

# Test sources, collected by tests/CMakeLists.txt.
set(VITRINE_DEVICE_TESTS
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m6502/tests/m6502_harte_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m6502/tests/m6502_program_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m6502/tests/m6510_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/via6522/tests/via6522_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_fuse_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_exerciser_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_disassembler_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/tests/sound_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/saa1099/tests/saa1099_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/sn76489/tests/sn76489_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/sid/tests/sid_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/disk_protection_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/floppy_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/nib_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/sam_format_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/acorn_format_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/nvram/am29f040/tests/am29f040_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/dac/tests/dac8_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/nvram/pcd8572/tests/pcd8572_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/tube/tests/tube_ula_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/cia6526/tests/cia6526_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/flux_format_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/wd1793_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/wd1772_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/upd765_command_set_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/upd765_fdc_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/c64tap_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/crtc6845/tests/crtc6845_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/crtc6845/tests/crtc6845_counting_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/crt_monitor/tests/crt_monitor_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/vic2/tests/vic2_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/tv_decoder/tests/tv_decoder_tests.cpp
  PARENT_SCOPE)

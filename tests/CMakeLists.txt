# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

find_package(Catch2 3 CONFIG REQUIRED)
include(Catch)

add_executable(vitrine_tests
  integration/osk_tests.cpp
  support/crt_reports.cpp
  integration/testcore_tests.cpp
  unit/automation/automation_tests.cpp
  unit/common/hash_tests.cpp
  unit/common/long_path_tests.cpp
  unit/common/rational_tests.cpp
  unit/frontend/bezel_tests.cpp
  unit/frontend/cassette_tests.cpp
  unit/frontend/drive_sounds_tests.cpp
  unit/frontend/viewer_frame_tests.cpp
  unit/frontend/window_layout_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/frontend/window_layout.cpp
  ${PROJECT_SOURCE_DIR}/src/frontend/drive_sounds.cpp
  ${PROJECT_SOURCE_DIR}/src/frontend/viewer_frame.cpp
  unit/frontend/fit_tests.cpp
  unit/frontend/key_presser_tests.cpp
  unit/emu/controller_tests.cpp
  unit/emu/settings_tests.cpp
  unit/emu/state_archive_tests.cpp
  unit/host/artwork_tests.cpp
  unit/host/libretro_names_tests.cpp
  unit/host/audio_rate_controller_tests.cpp
  unit/host/av_dump_tests.cpp
  unit/host/config_tests.cpp
  unit/host/core_settings_tests.cpp
  unit/host/debugger_tests.cpp
  unit/jukebox/player_tests.cpp
  unit/jukebox/ripper_tests.cpp
  unit/jukebox/sid_ripper_tests.cpp
  unit/jukebox/song_lengths_tests.cpp
  unit/jukebox/vgm_recorder_tests.cpp
  unit/host/firmware_tests.cpp
  unit/host/input_tests.cpp
  unit/host/media_files_tests.cpp
  unit/host/media_set_tests.cpp
  unit/host/midi_file_tests.cpp
  unit/host/recent_media_tests.cpp
  unit/host/movie_tests.cpp
  unit/host/savestate_tests.cpp
  unit/host/session_tests.cpp
  ${VITRINE_DEVICE_TESTS}
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/beta128_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/interface1_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/multiface_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/currah_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/zx_printer_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/zxc_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/multiload_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/rzx_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/scorpion_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/jukebox/tests/jukebox_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/jukebox/tests/vgm_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/jukebox/tests/etracker_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/jukebox/tests/sid_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/samcoupe/tests/samcoupe_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/mtx/tests/mtx_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zx81/tests/zx81_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/msx/tests/msx_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/enterprise/tests/enterprise_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zx80/tests/zx80_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/apple2/tests/apple2_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/devices/storage/floppy/controllers/disk2/tests/disk2_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/devices/storage/floppy/formats/apple/tests/apple_disk_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/devices/io/z80ctc/tests/z80ctc_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/devices/io/z80dart/tests/z80dart_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/devices/video/tms9918/tests/tms9918_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_boot_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/bbcmicro/tests/bbc_boot_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/dragon/tests/dragon_boot_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/dragon/tests/dragon_media_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/c16/tests/c16_boot_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/c16/tests/c16_media_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/c16/tests/c16_testprogs_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/vic20/tests/vic20_boot_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/vic20/tests/vic20_testprogs_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/vic20/tests/vic20_media_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/vic20/tests/vic20_cart_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/electron/tests/electron_boot_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/electron/tests/electron_media_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/electron/tests/electron_socket_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/electron/tests/electron_cart_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/electron/tests/electron_survey_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/bbcmicro/tests/bbc_b2_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/atari800/tests/atari800_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/c64/tests/c64_boot_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/oric/tests/oric_boot_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/oric/tests/oric_media_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/oric/tests/oric_machine_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/c64/tests/c64_tape_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/c64/tests/c64_disk_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/c64/tests/c64_cart_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/c64/tests/c64_expansion_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/c64/tests/c64_testprogs_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_asic_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_ppi_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_psg_reset_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_vgm_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_cartridge_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_media_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_disc_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_tape_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_peripheral_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_lightgun_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_timing_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_screen_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_drive_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_disc_read_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/amstradcpc/tests/cpc_misc_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/snapshot_to_disk_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/tape_to_disk_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/ear_feedback_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/io_contention_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/snow_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/ulaplus_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/flash_load_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/loader_accel_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/fdc_suite_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/mgt_interface_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/centronics_tests.cpp
  ${PROJECT_SOURCE_DIR}/src/cores/zxspectrum/tests/zx_tests.cpp)
find_package(nlohmann_json CONFIG REQUIRED)
target_compile_definitions(vitrine_tests PRIVATE VITRINE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
# tests/support: helpers shared by the tests (#include "support/...")
target_include_directories(vitrine_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
find_package(miniz CONFIG REQUIRED)
find_package(WavPack CONFIG REQUIRED)
target_link_libraries(vitrine_tests PRIVATE miniz::miniz WavPack::WavPack vitrine::devices vitrine::automation vitrine::cores vitrine::jukebox nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
vitrine_target_defaults(vitrine_tests)

catch_discover_tests(vitrine_tests)

# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

add_library(vitrine_galaksija STATIC
  galaksija/galaksija.cpp
  galaksija/galaksija.h
  galaksija/keyboard.cpp
  galaksija/keyboard.h
  galaksija/tape.cpp
  galaksija/tape.h)
target_link_libraries(vitrine_galaksija PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_galaksija)

add_library(vitrine_testcore STATIC
  testcore/testcore.cpp
  testcore/testcore.h)
target_link_libraries(vitrine_testcore PUBLIC vitrine::emu)
vitrine_target_defaults(vitrine_testcore)

add_library(vitrine_jukebox_core STATIC
  jukebox/ay_file.h
  jukebox/etracker.h
  jukebox/jukebox.cpp
  jukebox/jukebox.h
  jukebox/pixel_font.h
  jukebox/pt3.h
  jukebox/tracker.h
  jukebox/vgm.h
  jukebox/sid_file.h
)
target_link_libraries(vitrine_jukebox_core PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_c64)
vitrine_target_defaults(vitrine_jukebox_core)

add_library(vitrine_zxspectrum STATIC
  zxspectrum/hardware/datacorder.cpp
  zxspectrum/hardware/flash_load.cpp
  zxspectrum/hardware/loader_accel.cpp
  zxspectrum/hardware/datacorder.h
  zxspectrum/hardware/disk_controllers.cpp
  zxspectrum/hardware/cobra_disk.cpp
  zxspectrum/hardware/cobra_disk.h
  zxspectrum/hardware/hc_disk.cpp
  zxspectrum/hardware/hc_disk.h
  zxspectrum/hardware/mgt_interfaces.cpp
  zxspectrum/hardware/mgt_interfaces.h
  zxspectrum/hardware/interface1.cpp
  zxspectrum/hardware/interface1.h
  zxspectrum/hardware/multiface.cpp
  zxspectrum/hardware/multiface.h
  zxspectrum/hardware/currah.cpp
  zxspectrum/hardware/currah.h
  zxspectrum/hardware/timex_dock.cpp
  zxspectrum/hardware/timex_dock.h
  zxspectrum/hardware/zx_printer.cpp
  zxspectrum/hardware/zxc_cartridge.cpp
  zxspectrum/hardware/zx_printer.h
  zxspectrum/hardware/zxc_cartridge.h
  zxspectrum/media/mdr_catalogue.cpp
  zxspectrum/media/mdr_catalogue.h
  zxspectrum/hardware/disk_controllers.h
  zxspectrum/hardware/keyboards.cpp
  zxspectrum/hardware/keyboards.h
  zxspectrum/tools/multiload.cpp
  zxspectrum/tools/multiload.h
  zxspectrum/tools/snapshot_to_disk.cpp
  zxspectrum/tools/tape_to_disk.cpp
  zxspectrum/tools/snapshot_to_disk.h
  zxspectrum/tools/tape_to_disk.h
  zxspectrum/tools/z80_asm.h
  zxspectrum/hardware/input.h
  zxspectrum/machine/models.cpp
  zxspectrum/machine/net_random.h
  zxspectrum/machine/spectrum_base.cpp
  zxspectrum/machine/spectrum_base.h
  zxspectrum/machine/atm_turbo.cpp
  zxspectrum/machine/atm_turbo.h
  zxspectrum/machine/clones.cpp
  zxspectrum/machine/clones.h
  zxspectrum/machine/didaktik_m.cpp
  zxspectrum/machine/didaktik_m.h
  zxspectrum/machine/elwro.cpp
  zxspectrum/machine/elwro.h
  zxspectrum/machine/cobra.cpp
  zxspectrum/machine/cobra.h
  zxspectrum/machine/hc.cpp
  zxspectrum/machine/kay.cpp
  zxspectrum/machine/leningrad.cpp
  zxspectrum/machine/pevm_byte.cpp
  zxspectrum/machine/profi.cpp
  zxspectrum/machine/hc.h
  zxspectrum/machine/hobbit.cpp
  zxspectrum/machine/hobbit.h
  zxspectrum/machine/timex.cpp
  zxspectrum/machine/timex.h
  zxspectrum/machine/ula.cpp
  zxspectrum/machine/ula.h
  zxspectrum/media/rzx.h
  zxspectrum/media/snapshot.h
  zxspectrum/zx_spectrum.cpp
  zxspectrum/zx_spectrum.h)
find_package(miniz CONFIG REQUIRED)
target_link_libraries(vitrine_zxspectrum PUBLIC vitrine::emu PRIVATE vitrine::devices miniz::miniz)
vitrine_target_defaults(vitrine_zxspectrum)

add_library(vitrine_samcoupe STATIC
  samcoupe/keyboard.cpp
  samcoupe/keyboard.h
  samcoupe/sam_coupe.cpp
  samcoupe/sam_coupe.h)
target_link_libraries(vitrine_samcoupe PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_samcoupe)

add_library(vitrine_enterprise STATIC
  enterprise/enterprise.cpp
  enterprise/enterprise.h)
target_link_libraries(vitrine_enterprise PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_enterprise)

add_library(vitrine_amstradcpc STATIC
  amstradcpc/aleste.cpp
  amstradcpc/amstrad_cpc.cpp
  amstradcpc/amstrad_cpc.h
  amstradcpc/asic.cpp
  amstradcpc/gate_array.cpp
  amstradcpc/kc_compact.h
  amstradcpc/keyboard.cpp
  amstradcpc/loader_accel.cpp
  amstradcpc/loader_accel.h
  amstradcpc/keyboard.h
  amstradcpc/m4_board.cpp
  amstradcpc/m4_board.h
  amstradcpc/machine.cpp
  amstradcpc/machine.h
  amstradcpc/media.cpp
  amstradcpc/media.h)
target_link_libraries(vitrine_amstradcpc PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_amstradcpc)

add_library(vitrine_bbcmicro STATIC
  bbcmicro/bbc_micro.cpp
  bbcmicro/bbc_micro.h
  bbcmicro/keyboard.cpp
  bbcmicro/keyboard.h
  bbcmicro/machine.cpp
  bbcmicro/second_processor.cpp
  bbcmicro/second_processor.h
  bbcmicro/torch_card.cpp
  bbcmicro/torch_card.h
  bbcmicro/machine.h
  bbcmicro/video_ula.cpp
  bbcmicro/video_ula.h)
target_link_libraries(vitrine_bbcmicro PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_bbcmicro)

add_library(vitrine_c64 STATIC
  c64/c64.cpp
  c64/cartridge.cpp
  c64/cartridge.h
  c64/c64.h
  c64/keyboard.h
  c64/machine.cpp
  c64/machine.h
  c64/osk.cpp
  c64/osk.h
  c64/program_disk.cpp
  c64/program_disk.h
  c64/freezer.cpp
  c64/georam.cpp
  c64/georam.h
  c64/reu.cpp
  c64/reu.h
  c64/tape_media.cpp
  c64/tape_media.h
)
target_link_libraries(vitrine_c64 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_c64)

add_library(vitrine_atari800 STATIC
  atari800/atari800.cpp
  atari800/atari800.h
  atari800/cartridge.cpp
  atari800/cartridge.h
  atari800/keyboard.h
  atari800/machine.cpp
  atari800/machine.h
  atari800/osk.cpp
  atari800/osk.h
  atari800/palette.cpp
  atari800/palette.h
  atari800/program.cpp
  atari800/program.h
  atari800/sio.cpp
  atari800/sio.h
  atari800/tape.cpp
  atari800/tape.h
)
target_link_libraries(vitrine_atari800 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_atari800)
add_library(vitrine_thomson STATIC
  thomson/disk.cpp
  thomson/disk.h
  thomson/cassette.cpp
  thomson/cassette.h
  thomson/thomson.cpp
  thomson/thomson.h
  thomson/keyboard.cpp
  thomson/keyboard.h
  thomson/key_link.cpp
  thomson/key_link.h
  thomson/thmfc1.cpp
  thomson/thmfc1.h
  thomson/video.cpp
  thomson/machine.cpp
  thomson/machine.h)
target_link_libraries(vitrine_thomson PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_thomson)

add_library(vitrine_dragon STATIC
  dragon/dragon.cpp
  dragon/dragon.h
  dragon/keyboard.cpp
  dragon/keyboard.h
  dragon/machine.cpp
  dragon/machine.h)
target_link_libraries(vitrine_dragon PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_dragon)

add_library(vitrine_dragonbeta STATIC
  dragonbeta/dragonbeta.cpp
  dragonbeta/dragonbeta.h
  dragonbeta/keyboard.cpp
  dragonbeta/keyboard.h
  dragonbeta/machine.cpp
  dragonbeta/machine.h)
target_link_libraries(vitrine_dragonbeta PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_dragonbeta)

add_library(vitrine_c16 STATIC
  c16/c16.cpp
  c16/c16.h
  c16/keyboard.cpp
  c16/keyboard.h
  c16/machine.cpp
  c16/machine.h
  c16/tape_media.cpp
  c16/tape_media.h)
target_link_libraries(vitrine_c16 PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_c64)
vitrine_target_defaults(vitrine_c16)

add_library(vitrine_c128 STATIC
  c128/c128.cpp
  c128/c128.h
  c128/machine.cpp
  c128/machine.h)
target_link_libraries(vitrine_c128 PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_c64)
vitrine_target_defaults(vitrine_c128)

add_library(vitrine_c65 STATIC
  c65/c65.cpp
  c65/c65.h
  c65/machine.cpp
  c65/machine.h
  c65/osk.cpp
  c65/osk.h)
target_link_libraries(vitrine_c65 PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_c64)
vitrine_target_defaults(vitrine_c65)

add_library(vitrine_mega65 STATIC
  mega65/machine.cpp
  mega65/machine.h
  mega65/mega65.cpp
  mega65/mega65.h)
target_link_libraries(vitrine_mega65 PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_c64 vitrine_c65)
vitrine_target_defaults(vitrine_mega65)

add_library(vitrine_einstein STATIC
  einstein/disk.cpp
  einstein/disk.h
  einstein/einstein.cpp
  einstein/einstein.h
  einstein/keyboard.cpp
  einstein/keyboard.h)
target_link_libraries(vitrine_einstein PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_einstein)

# What the CP/M machines' cores share (cores/cpm/README.md).
add_library(vitrine_cpm STATIC
  cpm/cpm_machine.h
  cpm/daisy_chain.h
  cpm/floppy_board.cpp
  cpm/floppy_board.h
  cpm/key_caps.h
  cpm/mono_screen.cpp
  cpm/mono_screen.h
  cpm/raster_clock.h
  cpm/serial_clock.h)
target_link_libraries(vitrine_cpm PUBLIC vitrine::emu vitrine::devices)
vitrine_target_defaults(vitrine_cpm)

add_library(vitrine_osborne STATIC
  osborne/executive.cpp
  osborne/executive.h
  osborne/keyboard.cpp
  osborne/keyboard.h
  osborne/osborne.cpp
  osborne/osborne.h
  osborne/phosphor.h
  osborne/vixen.cpp
  osborne/vixen.h)
target_link_libraries(vitrine_osborne PUBLIC vitrine::emu PRIVATE vitrine_cpm)
vitrine_target_defaults(vitrine_osborne)

add_library(vitrine_kaypro STATIC
  kaypro/kaypro.cpp
  kaypro/kaypro.h
  kaypro/keyboard.cpp
  kaypro/keyboard.h
  kaypro/models.h)
target_link_libraries(vitrine_kaypro PUBLIC vitrine::emu PRIVATE vitrine_cpm)
vitrine_target_defaults(vitrine_kaypro)

add_library(vitrine_qx10 STATIC
  qx10/card8088.h
  qx10/graphics.cpp
  qx10/graphics.h
  qx10/icrt.cpp
  qx10/icrt.h
  qx10/keyboard.cpp
  qx10/keyboard.h
  qx10/qx10.cpp
  qx10/qx10.h)
target_link_libraries(vitrine_qx10 PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_qx10)

add_library(vitrine_m20 STATIC
  m20/card8086.h
  m20/floppy_unit.cpp
  m20/floppy_unit.h
  m20/keyboard.cpp
  m20/keyboard.h
  m20/m20.cpp
  m20/m20.h
  m20/memory_map.cpp
  m20/memory_map.h
  m20/printer_port.cpp
  m20/printer_port.h
  m20/video.cpp
  m20/video.h)
target_link_libraries(vitrine_m20 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_m20)

add_library(vitrine_mc10 STATIC
  mc10/mc10.cpp
  mc10/mc10.h
  mc10/machine.cpp
  mc10/machine.h
  mc10/keyboard.cpp
  mc10/keyboard.h
  mc10/model.h
  mc10/tape.cpp
  mc10/tape.h)
target_link_libraries(vitrine_mc10 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_mc10 vitrine_tvc)

add_library(vitrine_mz STATIC
  mz/cassette.cpp
  mz/cassette.h
  mz/gdg.cpp
  mz/gdg.h
  mz/keyboard.cpp
  mz/keyboard.h
  mz/mz.cpp
  mz/mz.h)
target_link_libraries(vitrine_mz PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_mz)

add_library(vitrine_ti99 STATIC
  ti99/cartridge.cpp
  ti99/cartridge.h
  ti99/cassette.cpp
  ti99/cassette.h
  ti99/console.cpp
  ti99/console.h
  ti99/disk.cpp
  ti99/disk.h
  ti99/disk_image.cpp
  ti99/disk_image.h
  ti99/grom.h
  ti99/speech.h
  ti99/ti99.cpp
  ti99/ti99.h)
target_link_libraries(vitrine_ti99 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_ti99)

add_library(vitrine_exl100 STATIC
  exl100/cassette.cpp
  exl100/cassette.h
  exl100/exl100.cpp
  exl100/exl100.h
  exl100/k7_format.cpp
  exl100/k7_format.h
  exl100/keyboard.cpp
  exl100/keyboard.h
  exl100/machine.cpp
  exl100/machine.h
  exl100/tms7042.cpp
  exl100/tms7042.h)
target_link_libraries(vitrine_exl100 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_exl100)

add_library(vitrine_mtx STATIC
  mtx/cfx.cpp
  mtx/cfx.h
  mtx/crt80.cpp
  mtx/crt80.h
  mtx/crt80_font.inc
  mtx/sdx.cpp
  mtx/sdx.h
  mtx/keyboard.cpp
  mtx/keyboard.h
  mtx/mtx.cpp
  mtx/mtx.h
  mtx/mtx_tape.cpp
  mtx/mtx_tape.h)
target_link_libraries(vitrine_mtx PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_mtx)

add_library(vitrine_pcw STATIC
  pcw/keyboard.cpp
  pcw/keyboard.h
  pcw/pcw.cpp
  pcw/pcw.h
  pcw/printer.cpp
  pcw/printer.h)
target_link_libraries(vitrine_pcw PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_pcw)

add_library(vitrine_lynx STATIC
  lynx/disk.cpp
  lynx/disk.h
  lynx/keyboard.cpp
  lynx/keyboard.h
  lynx/lynx.cpp
  lynx/lynx.h
  lynx/tap.cpp
  lynx/tap.h)
target_link_libraries(vitrine_lynx PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_lynx)

add_library(vitrine_fm7 STATIC
  fm7/fm7.cpp
  fm7/fm7.h
  fm7/keyboard.cpp
  fm7/keyboard.h
  fm7/video.cpp
  fm7/video.h)
target_link_libraries(vitrine_fm7 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_fm7)

add_library(vitrine_fm11 STATIC
  fm11/card8088.h
  fm11/display.cpp
  fm11/display.h
  fm11/fm11.cpp
  fm11/fm11.h
  fm11/keyboard.cpp
  fm11/keyboard.h)
target_link_libraries(vitrine_fm11 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_fm11)

add_library(vitrine_pc88 STATIC
  pc88/cassette.cpp
  pc88/cassette.h
  pc88/firmware.cpp
  pc88/firmware.h
  pc88/keyboard.cpp
  pc88/keyboard.h
  pc88/video.cpp
  pc88/video.h
  pc88/pc88.cpp
  pc88/pc88.h)
target_link_libraries(vitrine_pc88 PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_pc80s31)
vitrine_target_defaults(vitrine_pc88)

# The Commodore Amiga: vAmiga's emulation, vendored (amiga/vamiga), under Vitrine's core (amiga/).
include(amiga/vamiga/vamiga.cmake)
add_library(vitrine_amiga STATIC
  amiga/amiga_core.cpp
  amiga/amiga_core.h
  amiga/akiko.cpp
  amiga/akiko.h
  amiga/cdtv.cpp
  amiga/cdtv.h
  amiga/amiga_keyboard.cpp
  amiga/amiga_keyboard.h
  amiga/amiga_media.cpp
  amiga/amiga_media.h
  amiga/machine.cpp
  amiga/machine.h
  amiga/sdmac.cpp
  amiga/sdmac.h
  amiga/whdload.cpp
  amiga/whdload.h)
target_link_libraries(vitrine_amiga PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_vamiga)
vitrine_target_defaults(vitrine_amiga)

add_library(vitrine_kc85 STATIC
  kc85/firmware.cpp
  kc85/firmware.h
  kc85/keyboard.cpp
  kc85/keyboard.h
  kc85/modules.cpp
  kc85/modules.h
  kc85/video.cpp
  kc85/video.h
  kc85/kc85.cpp
  kc85/kc85.h)
target_link_libraries(vitrine_kc85 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_kc85)

# Parts the newer cores are put together from (src/cores/shared/README.md).
add_library(vitrine_cores_shared STATIC
  shared/ascii_keyboard.cpp
  shared/ascii_keyboard.h
  shared/bus_domain.h
  shared/capricorn_debug.h
  shared/calendar.cpp
  shared/calendar.h
  shared/cassette.cpp
  shared/cassette.h
  shared/cbm_drive.cpp
  shared/cbm_drive.h
  shared/cell_video.cpp
  shared/cell_video.h
  shared/cdp1802_debug.h
  shared/cdp1802_tape_skip.h
  shared/comx_programs.h
  shared/cosmac_machine.h
  shared/cosmac_programs.cpp
  shared/cosmac_programs.h
  shared/cpu_debug.h
  shared/disk_station.cpp
  shared/disk_station.h
  shared/i80186_unit.h
  shared/hd6301_debug.h
  shared/h19_console.cpp
  shared/h19_console.h
  shared/h19_keyboard.cpp
  shared/h19_keyboard.h
  shared/epson_drive_line.cpp
  shared/epson_drive_line.h
  shared/epson_drives.cpp
  shared/epson_drives.h
  shared/epson_keyboard.cpp
  shared/epson_keyboard.h
  shared/epson_sub_cpu.cpp
  shared/epson_sub_cpu.h
  shared/flux_station.cpp
  shared/flux_station.h
  shared/i8080_debug.h
  shared/i8086_unit.h
  shared/pdp11_debug.h
  shared/pdp11_tape_skip.h
  shared/i8080_tape_skip.h
  shared/luxor_drives.cpp
  shared/luxor_drives.h
  shared/m6800_debug.h
  shared/m6809_debug.h
  shared/m68000_debug.h
  shared/machine_base.h
  shared/matrix_keyboard.cpp
  shared/matrix_keyboard.h
  shared/pc_drives.cpp
  shared/pc_drives.h
  shared/panel_strip.cpp
  shared/panel_strip.h
  shared/sector_disk_slot.cpp
  shared/sector_disk_slot.h
  shared/usart_port.cpp
  shared/usart_port.h
  shared/pixie_screen.h
  shared/vis_screen.h
  shared/parallel_printer.h
  shared/image_file_slot.h
  shared/slot_bay.h
  shared/terminal_keyboard.cpp
  shared/terminal_keyboard.h
  shared/text_crtc.cpp
  shared/text_crtc.h
  shared/vdg_screen.h
  shared/vp128_station.cpp
  shared/vp128_station.h
  shared/z80_debug.h
  shared/z80_tape_skip.h)
target_link_libraries(vitrine_cores_shared PUBLIC vitrine::emu vitrine::devices)
vitrine_target_defaults(vitrine_cores_shared)

add_library(vitrine_z1013 STATIC
  z1013/headersave.cpp
  z1013/headersave.h
  z1013/keyboard.cpp
  z1013/keyboard.h
  z1013/z1013.cpp
  z1013/z1013.h)
target_link_libraries(vitrine_z1013 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_z1013)

add_library(vitrine_astrocade STATIC
  astrocade/astrocade.cpp
  astrocade/astrocade.h
  astrocade/audio_interface.cpp
  astrocade/audio_interface.h
  astrocade/cartridge.cpp
  astrocade/cartridge.h
  astrocade/controls.cpp
  astrocade/controls.h
  astrocade/expansion.cpp
  astrocade/expansion.h)
target_link_libraries(vitrine_astrocade PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_astrocade)

add_library(vitrine_apf STATIC
  apf/apf.cpp
  apf/apf.h
  apf/cartridge.cpp
  apf/cartridge.h
  apf/controls.cpp
  apf/controls.h
  apf/disks.cpp
  apf/disks.h
  apf/video.cpp
  apf/video.h)
target_link_libraries(vitrine_apf PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_apf)

add_library(vitrine_compucolor STATIC
  compucolor/compucolor.cpp
  compucolor/compucolor.h
  compucolor/disks.cpp
  compucolor/disks.h
  compucolor/keyboard.cpp
  compucolor/keyboard.h)
target_link_libraries(vitrine_compucolor PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_compucolor)

add_library(vitrine_videobrain STATIC
  videobrain/cartridge.cpp
  videobrain/cartridge.h
  videobrain/controls.cpp
  videobrain/controls.h
  videobrain/videobrain.cpp
  videobrain/videobrain.h)
target_link_libraries(vitrine_videobrain PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_videobrain)

add_library(vitrine_vip STATIC
  vip/vip.cpp
  vip/vip.h)
target_link_libraries(vitrine_vip PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_vip)

add_library(vitrine_elf2 STATIC
  elf2/elf2.cpp
  elf2/elf2.h)
target_link_libraries(vitrine_elf2 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_elf2)

add_library(vitrine_telmac STATIC
  telmac/telmac.cpp
  telmac/telmac.h)
target_link_libraries(vitrine_telmac PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_telmac)

add_library(vitrine_comx35 STATIC
  comx35/comx35.cpp
  comx35/comx35.h
  comx35/disk_card.cpp
  comx35/disk_card.h)
target_link_libraries(vitrine_comx35 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_comx35)

add_library(vitrine_pecom STATIC
  pecom/pecom.cpp
  pecom/pecom.h)
target_link_libraries(vitrine_pecom PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_pecom)

add_library(vitrine_tmc600 STATIC
  tmc600/tmc600.cpp
  tmc600/tmc600.h)
target_link_libraries(vitrine_tmc600 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_tmc600)
add_library(vitrine_husky STATIC
  husky/husky.cpp
  husky/husky.h
  husky/keyboard.cpp
  husky/keyboard.h
  husky/models.cpp
  husky/models.h
  husky/serial.cpp
  husky/serial.h)
target_link_libraries(vitrine_husky PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_husky)

add_library(vitrine_psion2 STATIC
  psion2/control_chip.cpp
  psion2/control_chip.h
  psion2/keyboard.cpp
  psion2/keyboard.h
  psion2/models.cpp
  psion2/models.h
  psion2/pack_slot.cpp
  psion2/pack_slot.h
  psion2/psion2.cpp
  psion2/psion2.h)
target_link_libraries(vitrine_psion2 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_psion2)

add_library(vitrine_z88 STATIC
  z88/blink.cpp
  z88/blink.h
  z88/card.cpp
  z88/card.h
  z88/card_slot.cpp
  z88/card_slot.h
  z88/imp_export.cpp
  z88/imp_export.h
  z88/keyboard.cpp
  z88/keyboard.h
  z88/lcd.cpp
  z88/lcd.h
  z88/legends.cpp
  z88/legends.h
  z88/z88.cpp
  z88/z88.h)
target_link_libraries(vitrine_z88 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_z88)
add_library(vitrine_nc100 STATIC
  nc100/keyboard.cpp
  nc100/keyboard.h
  nc100/legends.cpp
  nc100/legends.h
  nc100/memory_card.cpp
  nc100/memory_card.h
  nc100/nc100.cpp
  nc100/nc100.h
  nc100/tones.cpp
  nc100/tones.h
  nc100/xmodem_sender.cpp
  nc100/xmodem_sender.h)
target_link_libraries(vitrine_nc100 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_nc100)
add_library(vitrine_px8 STATIC
  px8/px8.cpp
  px8/px8.h
  px8/slave.cpp
  px8/slave.h)
target_link_libraries(vitrine_px8 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_px8)
add_library(vitrine_px4 STATIC
  px4/px4.cpp
  px4/px4.h
  px4/serial_unit.cpp
  px4/serial_unit.h)
target_link_libraries(vitrine_px4 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_px4)
add_library(vitrine_x07 STATIC
  x07/keyboard.cpp
  x07/keyboard.h
  x07/serial_unit.cpp
  x07/serial_unit.h
  x07/t6834.cpp
  x07/t6834.h
  x07/x07.cpp
  x07/x07.h)
target_link_libraries(vitrine_x07 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_x07)

add_library(vitrine_m100 STATIC
  m100/keyboard.cpp
  m100/keyboard.h
  m100/m100.cpp
  m100/m100.h
  m100/nec_basic.cpp
  m100/nec_basic.h
  m100/serial_computer.cpp
  m100/serial_computer.h)
target_link_libraries(vitrine_m100 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_m100)

add_library(vitrine_hx20 STATIC
  hx20/hx20.cpp
  hx20/hx20.h
  hx20/keyboard.cpp
  hx20/keyboard.h
  hx20/microcassette.cpp
  hx20/microcassette.h
  hx20/rom_cartridge.cpp
  hx20/rom_cartridge.h
  hx20/serial_computer.cpp
  hx20/serial_computer.h)
target_link_libraries(vitrine_hx20 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_hx20)

add_library(vitrine_segaai STATIC
  segaai/card.cpp
  segaai/card.h
  segaai/cpu_debug.h
  segaai/segaai.cpp
  segaai/segaai.h
  segaai/tape_drive.cpp
  segaai/tape_drive.h
  segaai/tape_layout.cpp
  segaai/tape_layout.h
  segaai/tape_receiver.cpp
  segaai/tape_receiver.h)
target_link_libraries(vitrine_segaai PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_segaai)

add_library(vitrine_tutor STATIC
  tutor/keyboard.cpp
  tutor/keyboard.h
  tutor/tms9995_debug.h
  tutor/tutor.cpp
  tutor/tutor.h)
target_link_libraries(vitrine_tutor PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_tutor)

add_library(vitrine_kc87 STATIC
  kc87/floppy.cpp
  kc87/floppy.h
  kc87/kc87.cpp
  kc87/kc87.h
  kc87/keyboard.cpp
  kc87/keyboard.h
  kc87/plotter.cpp
  kc87/plotter.h
  kc87/video.cpp
  kc87/video.h)
target_link_libraries(vitrine_kc87 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_kc87)

add_library(vitrine_vector06 STATIC
  vector06/keyboard.cpp
  vector06/keyboard.h
  vector06/vector06.cpp
  vector06/vector06.h
  vector06/video.cpp
  vector06/video.h)
target_link_libraries(vitrine_vector06 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_vector06)

add_library(vitrine_pasopia STATIC
  pasopia/disk_unit.cpp
  pasopia/disk_unit.h
  pasopia/display.cpp
  pasopia/display.h
  pasopia/keyboard.cpp
  pasopia/keyboard.h
  pasopia/pac.cpp
  pasopia/pac.h
  pasopia/pasopia.cpp
  pasopia/pasopia.h
  pasopia/video.cpp
  pasopia/video.h
  pasopia/video7.cpp
  pasopia/video7.h)
target_link_libraries(vitrine_pasopia PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_pasopia)

add_library(vitrine_iq151 STATIC
  iq151/iq151.cpp
  iq151/iq151.h
  iq151/keyboard.cpp
  iq151/keyboard.h
  iq151/timing.h
  iq151/video.cpp
  iq151/video.h)
target_link_libraries(vitrine_iq151 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_iq151)

add_library(vitrine_ondra STATIC
  ondra/keyboard.cpp
  ondra/keyboard.h
  ondra/ondra.cpp
  ondra/ondra.h
  ondra/tone.cpp
  ondra/tone.h
  ondra/tone_periods.cpp)
target_link_libraries(vitrine_ondra PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_ondra)

add_library(vitrine_a5105 STATIC
  a5105/a5105.cpp
  a5105/a5105.h
  a5105/keyboard.cpp
  a5105/keyboard.h
  a5105/video.cpp
  a5105/video.h)
target_link_libraries(vitrine_a5105 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_a5105)

add_library(vitrine_juku STATIC
  juku/juku.cpp
  juku/juku.h
  juku/keyboard.cpp
  juku/keyboard.h
  juku/mouse.cpp
  juku/mouse.h
  juku/video.cpp
  juku/video.h)
target_link_libraries(vitrine_juku PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_juku)

add_library(vitrine_pmd85 STATIC
  pmd85/keyboard.cpp
  pmd85/keyboard.h
  pmd85/memory.cpp
  pmd85/memory.h
  pmd85/pmd85.cpp
  pmd85/pmd85.h
  pmd85/tape_modem.cpp
  pmd85/tape_modem.h
  pmd85/video.cpp
  pmd85/video.h)
target_link_libraries(vitrine_pmd85 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_pmd85)

add_library(vitrine_newbrain STATIC
  newbrain/disk_controller.cpp
  newbrain/disk_controller.h
  newbrain/expansion.h
  newbrain/keyboard.cpp
  newbrain/keyboard.h
  newbrain/line_display.cpp
  newbrain/line_display.h
  newbrain/newbrain.cpp
  newbrain/newbrain.h
  newbrain/picture.cpp
  newbrain/picture.h
  newbrain/serial_printer.h)
target_link_libraries(vitrine_newbrain PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_newbrain)

add_library(vitrine_alphatronic STATIC
  alphatronic/alphatronic.cpp
  alphatronic/alphatronic.h
  alphatronic/keyboard.cpp
  alphatronic/keyboard.h
  alphatronic/tape_line.cpp
  alphatronic/tape_line.h
  alphatronic/video.cpp
  alphatronic/video.h)
target_link_libraries(vitrine_alphatronic PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_alphatronic)

add_library(vitrine_nabu STATIC
  nabu/keyboard.cpp
  nabu/keyboard.h
  nabu/nabu.cpp
  nabu/nabu.h
  nabu/network_adapter.cpp
  nabu/network_adapter.h)
target_link_libraries(vitrine_nabu PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_nabu)

add_library(vitrine_pk8000 STATIC
  pk8000/ide_card.cpp
  pk8000/ide_card.h
  pk8000/keyboard.cpp
  pk8000/keyboard.h
  pk8000/picture.cpp
  pk8000/picture.h
  pk8000/pk8000.cpp
  pk8000/pk8000.h
  pk8000/waits.cpp
  pk8000/waits.h)
target_link_libraries(vitrine_pk8000 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_pk8000)

add_library(vitrine_rm380z STATIC
  rm380z/keyboard.cpp
  rm380z/keyboard.h
  rm380z/rm380z.cpp
  rm380z/rm380z.h
  rm380z/video.cpp
  rm380z/video.h)
target_link_libraries(vitrine_rm380z PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_rm380z)

add_library(vitrine_rm480z STATIC
  rm480z/keyboard.cpp
  rm480z/keyboard.h
  rm480z/rm480z.cpp
  rm480z/rm480z.h
  rm480z/video.cpp
  rm480z/video.h)
target_link_libraries(vitrine_rm480z PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_rm480z)

add_library(vitrine_specnext STATIC
  specnext/copper.h
  specnext/divmmc.h
  specnext/keyboard.cpp
  specnext/keyboard.h
  specnext/memory.cpp
  specnext/memory.h
  specnext/multiface.h
  specnext/palette.h
  specnext/specnext.cpp
  specnext/specnext.h
  specnext/sprites.cpp
  specnext/sprites.h
  specnext/timing.h
  specnext/video.cpp
  specnext/video.h)
target_link_libraries(vitrine_specnext PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_specnext)

add_library(vitrine_tiki100 STATIC
  tiki100/keyboard.cpp
  tiki100/keyboard.h
  tiki100/tiki100.cpp
  tiki100/tiki100.h
  tiki100/video.cpp
  tiki100/video.h)
target_link_libraries(vitrine_tiki100 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_tiki100)

add_library(vitrine_dream6800 STATIC
  dream6800/dream6800.cpp
  dream6800/dream6800.h)
target_link_libraries(vitrine_dream6800 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_dream6800)

add_library(vitrine_pyldin STATIC
  pyldin/pyldin.cpp
  pyldin/pyldin.h)
target_link_libraries(vitrine_pyldin PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_pyldin)

add_library(vitrine_horizon STATIC
  horizon/horizon.cpp
  horizon/horizon.h)
target_link_libraries(vitrine_horizon PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_horizon)

add_library(vitrine_poly88 STATIC
  poly88/poly88.cpp
  poly88/poly88.h)
target_link_libraries(vitrine_poly88 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_poly88)

add_library(vitrine_cromemco STATIC
  cromemco/cromemco.cpp
  cromemco/cromemco.h)
target_link_libraries(vitrine_cromemco PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_cromemco)

add_library(vitrine_gigatron STATIC
  gigatron/gigatron.cpp
  gigatron/gigatron.h)
target_link_libraries(vitrine_gigatron PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_gigatron)

add_library(vitrine_cc40 STATIC
  cc40/cc40.cpp
  cc40/cc40.h)
target_link_libraries(vitrine_cc40 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_cc40)

add_library(vitrine_ti74 STATIC
  ti74/ti74.cpp
  ti74/ti74.h)
target_link_libraries(vitrine_ti74 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_ti74)

add_library(vitrine_altair680 STATIC
  altair/acia_port.cpp
  altair/acia_port.h
  altair680/altair680.cpp
  altair680/altair680.h)
target_link_libraries(vitrine_altair680 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_altair680)

add_library(vitrine_swtpc STATIC
  altair/acia_port.cpp
  altair/acia_port.h
  swtpc/swtpc.cpp
  swtpc/swtpc.h)
target_link_libraries(vitrine_swtpc PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_swtpc)

add_library(vitrine_jr100 STATIC
  jr100/jr100.cpp
  jr100/jr100.h
  jr100/keyboard.cpp
  jr100/keyboard.h
  jr100/tape_loader.cpp
  jr100/tape_loader.h)
target_link_libraries(vitrine_jr100 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_jr100)

add_library(vitrine_jr200 STATIC
  jr200/jr200.cpp
  jr200/jr200.h
  jr200/keyboard.cpp
  jr200/keyboard.h
  jr200/keyboard_processor.cpp
  jr200/keyboard_processor.h
  jr200/tape_loader.cpp
  jr200/tape_loader.h)
target_link_libraries(vitrine_jr200 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_jr200)

add_library(vitrine_basicmaster STATIC
  basicmaster/basicmaster.cpp
  basicmaster/basicmaster.h
  basicmaster/keyboard.cpp
  basicmaster/keyboard.h
  basicmaster/tape_input.cpp
  basicmaster/tape_input.h)
target_link_libraries(vitrine_basicmaster PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_basicmaster)

add_library(vitrine_bml3 STATIC
  bml3/bml3.cpp
  bml3/bml3.h
  bml3/keyboard.cpp
  bml3/keyboard.h
  bml3/s1_board.cpp
  bml3/s1_board.h
  bml3/s1_picture.cpp
  bml3/s1_picture.h
  bml3/tape_line.cpp
  bml3/tape_line.h
  bml3/video.cpp
  bml3/video.h)
target_link_libraries(vitrine_bml3 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_bml3)

add_library(vitrine_bk STATIC
  bk/bk.cpp
  bk/bk.h
  bk/keyboard.cpp
  bk/keyboard.h)
target_link_libraries(vitrine_bk PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_bk)

add_library(vitrine_lviv STATIC
  lviv/keyboard.cpp
  lviv/keyboard.h
  lviv/lviv.cpp
  lviv/lviv.h
  lviv/lvt.cpp
  lviv/lvt.h)
target_link_libraries(vitrine_lviv PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_lviv)

add_library(vitrine_abc80 STATIC
  abc80/abc80.cpp
  abc80/abc80.h
  abc80/keyboard.cpp
  abc80/keyboard.h
  abc80/video.cpp
  abc80/video.h)
target_link_libraries(vitrine_abc80 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_abc80)

add_library(vitrine_abc800 STATIC
  abc800/abc800.cpp
  abc800/abc800.h
  abc800/keyboard.cpp
  abc800/keyboard.h
  abc800/video.cpp
  abc800/video.h)
target_link_libraries(vitrine_abc800 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_abc800)

add_library(vitrine_ut88 STATIC
  ut88/keyboard.cpp
  ut88/keyboard.h
  ut88/led_board.cpp
  ut88/led_board.h
  ut88/models.cpp
  ut88/models.h
  ut88/quasi_disk.cpp
  ut88/quasi_disk.h
  ut88/tape.cpp
  ut88/tape.h
  ut88/text_machine.cpp
  ut88/text_machine.h
  ut88/ut88.cpp
  ut88/ut88.h)
target_link_libraries(vitrine_ut88 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::common vitrine::devices)
vitrine_target_defaults(vitrine_ut88)
add_library(vitrine_apple1 STATIC
  apple1/apple1.cpp
  apple1/apple1.h
  apple1/cassette_interface.cpp
  apple1/cassette_interface.h
  apple1/keyboard.cpp
  apple1/keyboard.h
  apple1/terminal.cpp
  apple1/terminal.h)
target_link_libraries(vitrine_apple1 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_apple1)

add_library(vitrine_apple3 STATIC
  apple3/apple3.cpp
  apple3/apple3.h
  apple3/disk_drives.cpp
  apple3/disk_drives.h
  apple3/game_port.cpp
  apple3/game_port.h
  apple3/keyboard.cpp
  apple3/keyboard.h
  apple3/memory.cpp
  apple3/memory.h
  apple3/video.cpp
  apple3/video.h)
target_link_libraries(vitrine_apple3 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_apple3)

add_library(vitrine_spc1000 STATIC
  spc1000/keyboard.cpp
  spc1000/keyboard.h
  spc1000/spc1000.cpp
  spc1000/spc1000.h
  spc1000/spc1500.cpp
  spc1000/spc1500.h
  spc1000/spc1500_video.cpp
  spc1000/spc1500_video.h)
target_link_libraries(vitrine_spc1000 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_spc1000)

add_library(vitrine_excalibur64 STATIC
  excalibur64/excalibur64.cpp
  excalibur64/excalibur64.h
  excalibur64/keyboard.cpp
  excalibur64/keyboard.h)
target_link_libraries(vitrine_excalibur64 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_excalibur64)

add_library(vitrine_laser500 STATIC
  laser500/disk_unit.cpp
  laser500/disk_unit.h
  laser500/keyboard.cpp
  laser500/keyboard.h
  laser500/laser500.cpp
  laser500/laser500.h)
target_link_libraries(vitrine_laser500 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_laser500)

add_library(vitrine_aquariusplus STATIC
  aquariusplus/aquariusplus.cpp
  aquariusplus/aquariusplus.h
  aquariusplus/built_in_files.cpp
  aquariusplus/built_in_files.h
  aquariusplus/coprocessor.cpp
  aquariusplus/coprocessor.h
  aquariusplus/keyboard.cpp
  aquariusplus/keyboard.h
  aquariusplus/programs.cpp
  aquariusplus/programs.h
  aquariusplus/video.cpp
  aquariusplus/video.h)
target_link_libraries(vitrine_aquariusplus PUBLIC vitrine::emu
  PRIVATE vitrine_cores_shared vitrine_aquarius vitrine::devices)
vitrine_target_defaults(vitrine_aquariusplus)

add_library(vitrine_rainbow STATIC
  ibmpc/serial_mouse.cpp
  ibmpc/serial_mouse.h
  rainbow/graphics.cpp
  rainbow/graphics.h
  rainbow/keyboard.cpp
  rainbow/keyboard.h
  rainbow/rainbow.cpp
  rainbow/rainbow.h
  rainbow/video.cpp
  rainbow/video.h)
target_link_libraries(vitrine_rainbow PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_rainbow)

add_library(vitrine_mbc55x STATIC
  mbc55x/keyboard.cpp
  mbc55x/keyboard.h
  mbc55x/machine.cpp
  mbc55x/machine.h
  mbc55x/mbc55x.cpp
  mbc55x/mbc55x.h)
target_link_libraries(vitrine_mbc55x PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_mbc55x)

add_library(vitrine_poisk STATIC
  poisk/keyboard.cpp
  poisk/keyboard.h
  poisk/machines.h
  poisk/ms1502.cpp
  poisk/poisk.cpp
  poisk/poisk.h
  poisk/poisk1.cpp
  poisk/soviet_pc.h)
target_link_libraries(vitrine_poisk PUBLIC vitrine::emu PRIVATE vitrine_ibmpc vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_poisk)

add_library(vitrine_bit90 STATIC
  bit90/bit90.cpp
  bit90/bit90.h
  bit90/keyboard.cpp
  bit90/keyboard.h)
target_link_libraries(vitrine_bit90 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_bit90)

add_library(vitrine_mc1000 STATIC
  mc1000/keyboard.cpp
  mc1000/keyboard.h
  mc1000/mc1000.cpp
  mc1000/mc1000.h)
target_link_libraries(vitrine_mc1000 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_mc1000)

add_library(vitrine_phc25 STATIC
  phc25/keyboard.cpp
  phc25/keyboard.h
  phc25/phc25.cpp
  phc25/phc25.h
  phc25/video.cpp
  phc25/video.h)
target_link_libraries(vitrine_phc25 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_phc25)

add_library(vitrine_rx78 STATIC
  rx78/keyboard.cpp
  rx78/keyboard.h
  rx78/rx78.cpp
  rx78/rx78.h
  rx78/video.cpp
  rx78/video.h)
target_link_libraries(vitrine_rx78 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_rx78)

add_library(vitrine_smc777 STATIC
  smc777/keyboard.cpp
  smc777/keyboard.h
  smc777/smc777.cpp
  smc777/smc777.h
  smc777/video.cpp
  smc777/video.h)
target_link_libraries(vitrine_smc777 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_smc777)

add_library(vitrine_fp1100 STATIC
  fp1100/fp1100.cpp
  fp1100/fp1100.h
  fp1100/keyboard.cpp
  fp1100/keyboard.h
  fp1100/second_processor.cpp
  fp1100/second_processor.h
  fp1100/tape_interface.cpp
  fp1100/tape_interface.h
  fp1100/video.cpp
  fp1100/video.h)
target_link_libraries(vitrine_fp1100 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_fp1100)

add_library(vitrine_multi8 STATIC
  multi8/keyboard.cpp
  multi8/keyboard.h
  multi8/multi8.cpp
  multi8/multi8.h
  multi8/tape_line.cpp
  multi8/tape_line.h
  multi8/video.cpp
  multi8/video.h)
target_link_libraries(vitrine_multi8 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_multi8)
add_library(vitrine_poly1 STATIC
  poly1/disks.cpp
  poly1/disks.h
  poly1/keyboard.cpp
  poly1/keyboard.h
  poly1/picture.cpp
  poly1/picture.h
  poly1/poly1.cpp
  poly1/poly1.h
  poly1/proteus.cpp
  poly1/proteus.h)
target_link_libraries(vitrine_poly1 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_poly1)

add_library(vitrine_cortex STATIC
  cortex/cortex.cpp
  cortex/cortex.h
  cortex/disk_unit.cpp
  cortex/disk_unit.h
  cortex/keyboard.cpp
  cortex/keyboard.h
  cortex/tape_modem.cpp
  cortex/tape_modem.h)
target_link_libraries(vitrine_cortex PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_cortex)

add_library(vitrine_triton STATIC
  triton/keyboard.cpp
  triton/keyboard.h
  triton/tape_port.cpp
  triton/tape_port.h
  triton/triton.cpp
  triton/triton.h)
target_link_libraries(vitrine_triton PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_triton)

vitrine_add_moira(vitrine_moira_applix vitrine::cores::applix
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_applix STATIC
  applix/applix.cpp
  applix/applix.h
  applix/disk_card.cpp
  applix/disk_card.h
  applix/keyboard_line.cpp
  applix/keyboard_line.h
  applix/video.cpp
  applix/video.h)
target_link_libraries(vitrine_applix PUBLIC vitrine::emu
  PRIVATE vitrine_cores_shared vitrine_ibmpc vitrine::devices vitrine_moira_applix)
vitrine_target_defaults(vitrine_applix)

add_library(vitrine_pegasus STATIC
  pegasus/keyboard.cpp
  pegasus/keyboard.h
  pegasus/pegasus.cpp
  pegasus/pegasus.h)
target_link_libraries(vitrine_pegasus PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_pegasus)

add_library(vitrine_dai STATIC
  dai/dai.cpp
  dai/dai.h
  dai/keyboard.cpp
  dai/keyboard.h
  dai/sound.cpp
  dai/sound.h
  dai/video.cpp
  dai/video.h)
target_link_libraries(vitrine_dai PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_dai)

add_library(vitrine_primo STATIC
  primo/colour_adapter.cpp
  primo/colour_adapter.h
  primo/joystick.cpp
  primo/joystick.h
  primo/keyboard.cpp
  primo/keyboard.h
  primo/primo.cpp
  primo/primo.h
  primo/tape_files.cpp
  primo/tape_files.h)
target_link_libraries(vitrine_primo PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_primo)

add_library(vitrine_orion128 STATIC
  orion128/keyboard.cpp
  orion128/keyboard.h
  orion128/orion128.cpp
  orion128/orion128.h)
target_link_libraries(vitrine_orion128 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_orion128)

add_library(vitrine_agat STATIC
  agat/agat.cpp
  agat/agat.h
  agat/disks.cpp
  agat/disks.h
  agat/keyboard.cpp
  agat/keyboard.h
  agat/video.cpp
  agat/video.h)
target_link_libraries(vitrine_agat PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_agat)

add_library(vitrine_uknc STATIC
  uknc/channels.h
  uknc/display.cpp
  uknc/display.h
  uknc/keyboard.cpp
  uknc/keyboard.h
  uknc/timer.h
  uknc/uknc.cpp
  uknc/uknc.h)
target_link_libraries(vitrine_uknc PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_uknc)

add_library(vitrine_dvk STATIC
  dvk/console.cpp
  dvk/console.h
  dvk/disks.cpp
  dvk/disks.h
  dvk/dvk.cpp
  dvk/dvk.h
  dvk/dvk1.cpp
  dvk/dvk1.h
  dvk/graphics.cpp
  dvk/graphics.h
  dvk/ie15.cpp
  dvk/ie15.h
  dvk/ie15_keyboard.cpp
  dvk/ie15_keyboard.h
  dvk/keyboard.cpp
  dvk/keyboard.h
  dvk/roms.cpp
  dvk/roms.h
  dvk/terminal.cpp
  dvk/terminal.h)
target_link_libraries(vitrine_dvk PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_dvk)

add_library(vitrine_korvet STATIC
  korvet/keyboard.cpp
  korvet/keyboard.h
  korvet/korvet.cpp
  korvet/korvet.h)
target_link_libraries(vitrine_korvet PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_korvet)

add_library(vitrine_specialist STATIC
  specialist/keyboard.cpp
  specialist/keyboard.h
  specialist/specialist.cpp
  specialist/specialist.h)
target_link_libraries(vitrine_specialist PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_specialist)

add_library(vitrine_sprinter STATIC
  sprinter/accelerator.h
  sprinter/clock_ram.h
  sprinter/covox_blaster.cpp
  sprinter/covox_blaster.h
  sprinter/drives.cpp
  sprinter/drives.h
  sprinter/input.cpp
  sprinter/input.h
  sprinter/sprinter.cpp
  sprinter/sprinter.h
  sprinter/video.cpp
  sprinter/video.h)
target_link_libraries(vitrine_sprinter PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine_ibmpc vitrine::devices)
vitrine_target_defaults(vitrine_sprinter)

add_library(vitrine_x1 STATIC
  x1/sub_cpu.cpp
  x1/sub_cpu.h
  x1/video.cpp
  x1/video.h
  x1/x1.cpp
  x1/x1.h)
target_link_libraries(vitrine_x1 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_x1)

add_library(vitrine_msx STATIC
  msx/cartridge.cpp
  msx/cartridge.h
  msx/disk.cpp
  msx/disk.h
  msx/known_roms.inc
  msx/keyboard.cpp
  msx/keyboard.h
  msx/msx.cpp
  msx/msx.h
  msx/turbor.cpp
  msx/turbor.h)
target_link_libraries(vitrine_msx PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_msx)

add_library(vitrine_svi STATIC
  svi/disk.cpp
  svi/disk.h
  svi/keyboard.cpp
  svi/keyboard.h
  svi/svi.cpp
  svi/svi.h)
target_link_libraries(vitrine_svi PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_svi)

add_library(vitrine_crvision STATIC
  crvision/cartridge.cpp
  crvision/cartridge.h
  crvision/crvision.cpp
  crvision/crvision.h
  crvision/keyboard.cpp
  crvision/keyboard.h)
target_link_libraries(vitrine_crvision PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_crvision)

add_library(vitrine_sc3000 STATIC
  sc3000/cartridge.cpp
  sc3000/cartridge.h
  sc3000/keyboard.cpp
  sc3000/keyboard.h
  sc3000/sc3000.cpp
  sc3000/sc3000.h
  sc3000/sf7000.cpp
  sc3000/sf7000.h
  sc3000/tape.cpp
  sc3000/tape.h)
target_link_libraries(vitrine_sc3000 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_sc3000)

add_library(vitrine_altair STATIC
  altair/acia_port.cpp
  altair/acia_port.h
  altair/altair.cpp
  altair/altair.h
  altair/disk_drives.cpp
  altair/disk_drives.h
  altair/front_panel.cpp
  altair/front_panel.h
  altair/s100_machine.cpp
  altair/s100_machine.h)
target_link_libraries(vitrine_altair PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_altair)

add_library(vitrine_heathkit STATIC
  heathkit/cassette_card.cpp
  heathkit/cassette_card.h
  heathkit/h17_drives.cpp
  heathkit/h17_drives.h
  heathkit/h89.cpp
  heathkit/h89.h
  heathkit/h8.cpp
  heathkit/h8.h
  heathkit/h8_panel.cpp
  heathkit/h8_panel.h
  heathkit/heathkit.cpp
  heathkit/heathkit.h
  heathkit/serial_console.cpp
  heathkit/serial_console.h)
target_link_libraries(vitrine_heathkit PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_heathkit)

add_library(vitrine_sol20 STATIC
  sol20/keyboard.cpp
  sol20/keyboard.h
  sol20/sol20.cpp
  sol20/sol20.h)
target_link_libraries(vitrine_sol20 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_sol20)

add_library(vitrine_sorcerer STATIC
  sorcerer/keyboard.cpp
  sorcerer/keyboard.h
  sorcerer/micropolis.cpp
  sorcerer/micropolis.h
  sorcerer/sorcerer.cpp
  sorcerer/sorcerer.h)
target_link_libraries(vitrine_sorcerer PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_sorcerer)

add_library(vitrine_cgenie STATIC
  cgenie/cgenie.cpp
  cgenie/cgenie.h
  cgenie/disk.cpp
  cgenie/disk.h
  cgenie/keyboard.cpp
  cgenie/keyboard.h
  cgenie/tape.cpp
  cgenie/tape.h
  cgenie/video.cpp
  cgenie/video.h)
target_link_libraries(vitrine_cgenie PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_cgenie)

add_library(vitrine_trs80 STATIC
  trs80/aster_video.cpp
  trs80/aster_video.h
  trs80/disk.cpp
  trs80/disk.h
  trs80/graphics_board.cpp
  trs80/lnw80_video.cpp
  trs80/graphics_board.h
  trs80/keyboard.cpp
  trs80/keyboard.h
  trs80/max80.cpp
  trs80/max80.h
  trs80/meritum.cpp
  trs80/meritum.h
  trs80/meritum_disk.cpp
  trs80/meritum_disk.h
  trs80/tape.cpp
  trs80/tape.h
  trs80/trs80.cpp
  trs80/trs80.h
  trs80/video.cpp
  trs80/video.h)
target_link_libraries(vitrine_trs80 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_trs80)

add_library(vitrine_trs80m2 STATIC
  trs80m2/keyboard.cpp
  trs80m2/keyboard.h
  trs80m2/trs80m2.cpp
  trs80m2/trs80m2.h)
target_link_libraries(vitrine_trs80m2 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_trs80m2)

add_library(vitrine_m5 STATIC
  m5/keyboard.cpp
  m5/keyboard.h
  m5/m5.cpp
  m5/m5.h
  m5/m5_tape.cpp
  m5/m5_tape.h)
target_link_libraries(vitrine_m5 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_m5)

add_library(vitrine_pv2000 STATIC
  pv2000/keyboard.cpp
  pv2000/keyboard.h
  pv2000/pv2000.cpp
  pv2000/pv2000.h)
target_link_libraries(vitrine_pv2000 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_pv2000)

add_library(vitrine_zx80 STATIC
  zx80/keyboard.cpp
  zx80/keyboard.h
  zx80/zx_tape.cpp
  zx80/zx_tape.h
  zx80/zx80.cpp
  zx80/zx80.h)
target_link_libraries(vitrine_zx80 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_zx80)

add_library(vitrine_oric STATIC
  oric/keyboard.cpp
  oric/keyboard.h
  oric/machine.cpp
  oric/machine.h
  oric/oric.cpp
  oric/oric.h
  oric/ula.cpp
  oric/ula.h)
target_link_libraries(vitrine_oric PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_oric)

add_library(vitrine_vic20 STATIC
  vic20/banked.cpp
  vic20/cartridge.cpp
  vic20/cartridge.h
  vic20/keyboard.h
  vic20/machine.cpp
  vic20/machine.h
  vic20/media.cpp
  vic20/media.h
  vic20/osk.cpp
  vic20/osk.h
  vic20/vic20.cpp
  vic20/vic20.h)
target_link_libraries(vitrine_vic20 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_vic20)

add_library(vitrine_electron STATIC
  electron/electron.cpp
  electron/electron.h
  electron/keyboard.cpp
  electron/keyboard.h
  electron/machine.cpp
  electron/machine.h)
target_link_libraries(vitrine_electron PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_electron)

add_library(vitrine_atom STATIC
  atom/atom.cpp
  atom/atom.h
  atom/keyboard.cpp
  atom/keyboard.h
  atom/machine.cpp
  atom/machine.h)
target_link_libraries(vitrine_atom PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_atom)

add_library(vitrine_vtech STATIC
  vtech/vtech.cpp
  vtech/vtech.h
  vtech/machine.cpp
  vtech/machine.h
  vtech/disk.cpp
  vtech/disk.h
  vtech/keyboard.cpp
  vtech/keyboard.h
  vtech/tape.cpp
  vtech/tape.h)
target_link_libraries(vitrine_vtech PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_vtech)

add_library(vitrine_apple2 STATIC apple2/apple2.cpp)
target_link_libraries(vitrine_apple2 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_apple2)

add_library(vitrine_apple2gs STATIC
  apple2gs/apple2gs.cpp
  apple2gs/apple2gs.h
  apple2gs/block_disk.cpp
  apple2gs/block_disk.h
  apple2gs/disk_port.cpp
  apple2gs/disk_port.h
  apple2gs/firmware.cpp
  apple2gs/firmware.h
  apple2gs/key_glu.cpp
  apple2gs/key_glu.h
  apple2gs/keyboard.cpp
  apple2gs/keyboard.h
  apple2gs/machine.cpp
  apple2gs/machine.h
  apple2gs/smartport.cpp
  apple2gs/smartport.h
  apple2gs/sound_glu.cpp
  apple2gs/sound_glu.h
  apple2gs/timing.h
  apple2gs/video.cpp
  apple2gs/video.h)
target_link_libraries(vitrine_apple2gs PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_apple2gs)

add_library(vitrine_vg5000 STATIC
  vg5000/keyboard.cpp
  vg5000/keyboard.h
  vg5000/machine.cpp
  vg5000/machine.h
  vg5000/tape.cpp
  vg5000/tape.h
  vg5000/vg5000.cpp
  vg5000/vg5000.h)
target_link_libraries(vitrine_vg5000 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_vg5000)

add_library(vitrine_p2000t STATIC
  p2000t/keyboard.cpp
  p2000t/keyboard.h
  p2000t/machine.cpp
  p2000t/machine.h
  p2000t/mdcr.cpp
  p2000t/mdcr.h
  p2000t/p2000t.cpp
  p2000t/p2000t.h)
target_link_libraries(vitrine_p2000t PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_p2000t)

add_library(vitrine_super80 STATIC
  super80/keyboard.cpp
  super80/keyboard.h
  super80/super80.cpp
  super80/super80.h)
target_link_libraries(vitrine_super80 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_super80)

add_library(vitrine_jupace STATIC
  jupace/deep_thought.cpp
  jupace/deep_thought.h
  jupace/dti.h
  jupace/jupace.cpp
  jupace/jupace.h
  jupace/jupace_tape.cpp
  jupace/jupace_tape.h
  jupace/keyboard.cpp
  jupace/keyboard.h)
target_link_libraries(vitrine_jupace PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_jupace)

add_library(vitrine_nascom STATIC
  nascom/nascom.cpp
  nascom/nascom.h
  nascom/keyboard.cpp
  nascom/keyboard.h
  nascom/uart.cpp
  nascom/uart.h
  nascom/cassette.cpp
  nascom/cassette.h)
target_link_libraries(vitrine_nascom PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_nascom)

# All compiled-in cores, behind one registry.
add_library(vitrine_microbee STATIC
  microbee/disk.cpp
  microbee/disk.h
  microbee/keyboard.cpp
  microbee/keyboard.h
  microbee/microbee.cpp
  microbee/microbee.h
  microbee/microbee_tape.cpp
  microbee/microbee_tape.h)
target_link_libraries(vitrine_microbee PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_microbee)

add_library(vitrine_adam STATIC
  adam/adam.cpp
  adam/adam.h
  adam/disk.cpp
  adam/disk.h
  adam/firmware.cpp
  adam/firmware.h
  adam/keyboard.cpp
  adam/keyboard.h)
target_link_libraries(vitrine_adam PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_adamnet)
vitrine_target_defaults(vitrine_adam)

add_library(vitrine_tvc STATIC
  tvc/cassette.cpp
  tvc/cassette.h
  tvc/hbf.cpp
  tvc/hbf.h
  tvc/keyboard.cpp
  tvc/keyboard.h
  tvc/tvc.cpp
  tvc/tvc.h)
target_link_libraries(vitrine_tvc PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_tvc)

add_library(vitrine_attache STATIC
  attache/attache.cpp
  attache/attache.h
  attache/keyboard.cpp
  attache/keyboard.h)
target_link_libraries(vitrine_attache PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_attache)

add_library(vitrine_v1050 STATIC
  v1050/display.cpp
  v1050/display.h
  v1050/handshake.h
  v1050/keyboard.cpp
  v1050/keyboard.h
  v1050/v1050.cpp
  v1050/v1050.h)
target_link_libraries(vitrine_v1050 PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_v1050)

add_library(vitrine_rc702 STATIC
  rc702/keyboard.cpp
  rc702/keyboard.h
  rc702/rc702.cpp
  rc702/rc702.h)
target_link_libraries(vitrine_rc702 PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_rc702)

add_library(vitrine_idpartner STATIC
  idpartner/graphics_card.cpp
  idpartner/graphics_card.h
  idpartner/idpartner.cpp
  idpartner/idpartner.h
  idpartner/keyboard.cpp
  idpartner/keyboard.h)
target_link_libraries(vitrine_idpartner PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_idpartner)

add_library(vitrine_ampro STATIC
  ampro/ampro.cpp
  ampro/ampro.h)
target_link_libraries(vitrine_ampro PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_ampro)

add_library(vitrine_pcw16 STATIC
  pcw16/anne.cpp
  pcw16/anne.h
  pcw16/mouse.cpp
  pcw16/mouse.h
  pcw16/pcw16.cpp
  pcw16/pcw16.h)
target_link_libraries(vitrine_pcw16 PUBLIC vitrine::emu PRIVATE vitrine_ibmpc vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_pcw16)

add_library(vitrine_bondwell STATIC
  bondwell/bondwell.cpp
  bondwell/bondwell.h
  bondwell/bondwell14.cpp
  bondwell/bondwell14.h
  bondwell/bondwell2.cpp
  bondwell/bondwell2.h
  bondwell/keyboard14.cpp
  bondwell/keyboard14.h
  bondwell/keyboard2.cpp
  bondwell/keyboard2.h
  bondwell/roms.cpp
  bondwell/roms.h)
target_link_libraries(vitrine_bondwell PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_bondwell)

add_library(vitrine_zorba STATIC
  zorba/keyboard.cpp
  zorba/keyboard.h
  zorba/zorba.cpp
  zorba/zorba.h)
target_link_libraries(vitrine_zorba PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_zorba)

add_library(vitrine_xerox820 STATIC
  xerox820/keyboard.cpp
  xerox820/keyboard.h
  xerox820/models.h
  xerox820/xerox820.cpp
  xerox820/xerox820.h)
target_link_libraries(vitrine_xerox820 PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_xerox820)

add_library(vitrine_cores STATIC
  registry.cpp
  registry.h)
add_library(vitrine::cores ALIAS vitrine_cores)
add_library(vitrine_zx81 STATIC
  zx81/keyboard.cpp
  zx81/keyboard.h
  zx81/lambda8300.cpp
  zx81/lambda8300.h
  zx81/zx81.cpp
  zx81/zx81.h
  zx81/zx81_disk.cpp
  zx81/zx81_disk.h
  zx81/zx81_tape.h)
target_link_libraries(vitrine_zx81 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_zx81)
add_library(vitrine_aquarius STATIC
  aquarius/aquarius.cpp
  aquarius/aquarius.h
  aquarius/caq.cpp
  aquarius/caq.h
  aquarius/keyboard.cpp
  aquarius/keyboard.h)
target_link_libraries(vitrine_aquarius PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_aquarius)

add_library(vitrine_pet STATIC pet/pet.cpp pet/pet.h pet/media.cpp pet/media.h pet/keyboard.h pet/firmware.inc)
add_library(vitrine::pet ALIAS vitrine_pet)
target_link_libraries(vitrine_pet PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_pet)

add_library(vitrine_cbm2 STATIC
  cbm2/cbm2.cpp
  cbm2/cbm2.h
  cbm2/keyboard.h
  cbm2/machine.cpp
  cbm2/machine.h
  cbm2/media.cpp
  cbm2/media.h
  cbm2/osk.cpp
  cbm2/osk.h)
target_link_libraries(vitrine_cbm2 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_cbm2)

add_library(vitrine_radio86rk STATIC
  radio86rk/keyboard.cpp
  radio86rk/keyboard.h
  radio86rk/partner.cpp
  radio86rk/partner.h
  radio86rk/radio86rk.cpp
  radio86rk/radio86rk.h)
target_link_libraries(vitrine_radio86rk PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_radio86rk)

vitrine_add_moira(vitrine_moira_st vitrine::cores::atarist
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_atarist STATIC atarist/atarist.cpp atarist/atarist.h atarist/disks.cpp atarist/disks.h
  atarist/acsi.cpp atarist/acsi.h
  atarist/ikbd.cpp atarist/ikbd.h atarist/ikbd_protocol.cpp atarist/ikbd_protocol.h atarist/blitter.cpp atarist/blitter.h
  atarist/mega_ste.cpp atarist/mega_ste.h
  atarist/dma_sound.cpp atarist/dma_sound.h atarist/ports.cpp atarist/ports.h)
target_link_libraries(vitrine_atarist PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_moira_st)
vitrine_target_defaults(vitrine_atarist)
target_link_libraries(vitrine_cores PRIVATE vitrine_atarist)
target_link_libraries(vitrine_cores PRIVATE vitrine_sprinter)

# The TT030 and the Falcon030: cores of their own over the ST's parts, each with its own copy of the processor, a 68030.
vitrine_add_moira(vitrine_moira_atari030 vitrine::cores::atari030
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_atari030 STATIC
  atari030/atari030.cpp
  atari030/atari030.h
  atari030/clocks.h
  atari030/firmware.cpp
  atari030/firmware.h
  atari030/nvram.cpp
  atari030/nvram.h
  atari030/storage.cpp
  atari030/storage.h
  atari030/table_walk.h
  atari030/tt_scsi.cpp
  atari030/tt_scsi.h
  atari030/tt_video.cpp
  atari030/tt_video.h)
target_link_libraries(vitrine_atari030 PUBLIC vitrine::emu PRIVATE vitrine_atarist vitrine::devices
                                                                   vitrine_moira_atari030)
vitrine_target_defaults(vitrine_atari030)
target_link_libraries(vitrine_cores PRIVATE vitrine_atari030)

vitrine_add_moira(vitrine_moira_falcon030 vitrine::cores::falcon030
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_falcon030 STATIC
  falcon030/crossbar.cpp
  falcon030/crossbar.h
  falcon030/falcon030.cpp
  falcon030/falcon030.h
  falcon030/falcon_scsi.cpp
  falcon030/falcon_scsi.h
  falcon030/firmware.cpp
  falcon030/firmware.h
  falcon030/pads.cpp
  falcon030/pads.h
  falcon030/storage.cpp
  falcon030/storage.h
  falcon030/videl.cpp
  falcon030/videl.h)
target_link_libraries(vitrine_falcon030 PUBLIC vitrine::emu PRIVATE vitrine_atari030 vitrine_atarist vitrine::devices
                                                                    vitrine_moira_falcon030)
vitrine_target_defaults(vitrine_falcon030)
target_link_libraries(vitrine_cores PRIVATE vitrine_falcon030)

add_library(vitrine_pc98 STATIC
  pc98/board.cpp
  pc98/board.h
  pc98/clock.h
  pc98/disks.cpp
  pc98/disks.h
  pc98/firmware.cpp
  pc98/firmware.h
  pc98/graphics_memory.cpp
  pc98/graphics_memory.h
  pc98/hard_disk_image.cpp
  pc98/hard_disk_image.h
  pc98/ide.cpp
  pc98/ide.h
  pc98/keyboard.cpp
  pc98/keyboard.h
  pc98/model.h
  pc98/mouse.cpp
  pc98/mouse.h
  pc98/pc98.cpp
  pc98/pc98.h
  pc98/pegc.cpp
  pc98/pegc.h
  pc98/processors.cpp
  pc98/processors.h
  pc98/sasi.cpp
  pc98/sasi.h
  pc98/sound_boards.cpp
  pc98/sound_boards.h
  pc98/video.cpp
  pc98/video.h)
target_link_libraries(vitrine_pc98 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_pc98)
target_link_libraries(vitrine_cores PRIVATE vitrine_pc98)

add_library(vitrine_pc88va STATIC
  pc88va/board.cpp
  pc88va/board.h
  pc88va/clock.h
  pc88va/disks.cpp
  pc88va/disks.h
  pc88va/firmware.cpp
  pc88va/firmware.h
  pc88va/graphics_memory.cpp
  pc88va/graphics_memory.h
  pc88va/keyboard.cpp
  pc88va/keyboard.h
  pc88va/pc88va.cpp
  pc88va/pc88va.h
  pc88va/sgp.cpp
  pc88va/sgp.h
  pc88va/sound.cpp
  pc88va/sound.h
  pc88va/video.cpp
  pc88va/video.h)
target_link_libraries(vitrine_pc88va PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_pc80s31)
vitrine_target_defaults(vitrine_pc88va)
target_link_libraries(vitrine_cores PRIVATE vitrine_pc88va)

vitrine_add_moira(vitrine_moira_x68000 vitrine::cores::x68000
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_x68000 STATIC x68000/x68000.cpp x68000/x68000.h x68000/bus.h x68000/firmware.cpp x68000/firmware.h
  x68000/video.cpp x68000/video.h x68000/disks.cpp x68000/disks.h x68000/sasi.cpp x68000/sasi.h
  x68000/keyboard.cpp x68000/keyboard.h x68000/gamepads.cpp x68000/gamepads.h)
target_link_libraries(vitrine_x68000 PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_moira_x68000)
vitrine_target_defaults(vitrine_x68000)
target_link_libraries(vitrine_cores PRIVATE vitrine_x68000)

add_library(vitrine_fmtowns STATIC
  fmtowns/board.cpp
  fmtowns/board.h
  fmtowns/cd_drive.cpp
  fmtowns/cd_drive.h
  fmtowns/clock.h
  fmtowns/disks.cpp
  fmtowns/disks.h
  fmtowns/firmware.cpp
  fmtowns/firmware.h
  fmtowns/fmtowns.cpp
  fmtowns/fmtowns.h
  fmtowns/gamepads.cpp
  fmtowns/gamepads.h
  fmtowns/hard_disk_image.cpp
  fmtowns/hard_disk_image.h
  fmtowns/keyboard.cpp
  fmtowns/keyboard.h
  fmtowns/model.h
  fmtowns/processor.cpp
  fmtowns/processor.h
  fmtowns/scsi.cpp
  fmtowns/scsi.h
  fmtowns/sprites.cpp
  fmtowns/sprites.h
  fmtowns/video.cpp
  fmtowns/video.h)
target_link_libraries(vitrine_fmtowns PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_fmtowns)
target_link_libraries(vitrine_cores PRIVATE vitrine_fmtowns)

add_library(vitrine_ibmpc STATIC
  ibmpc/amstrad_system.cpp
  ibmpc/amstrad_video.cpp
  ibmpc/at_board.cpp
  ibmpc/at_board.h
  ibmpc/at_keys.cpp
  ibmpc/at_keys.h
  ibmpc/at_machine.cpp
  ibmpc/at_machine.h
  ibmpc/board.cpp
  ibmpc/board.h
  ibmpc/cassette.cpp
  ibmpc/cassette.h
  ibmpc/cga.cpp
  ibmpc/cga.h
  ibmpc/color_monitor.cpp
  ibmpc/color_monitor.h
  ibmpc/composite.cpp
  ibmpc/composite.h
  ibmpc/disks.cpp
  ibmpc/disks.h
  ibmpc/firmware.cpp
  ibmpc/firmware.h
  ibmpc/game_port.cpp
  ibmpc/game_port.h
  ibmpc/ibmpc.cpp
  ibmpc/ibmpc.h
  ibmpc/iga.cpp
  ibmpc/iga.h
  ibmpc/jr_keyboard_line.cpp
  ibmpc/jr_keyboard_line.h
  ibmpc/jr_video.cpp
  ibmpc/jr_video.h
  ibmpc/keyboard.cpp
  ibmpc/keyboard.h
  ibmpc/keyboard_layouts.cpp
  ibmpc/keyboard_layouts.h
  ibmpc/m24_system.cpp
  ibmpc/m24_system.h
  ibmpc/m24_video.cpp
  ibmpc/m24_video.h
  ibmpc/mda.cpp
  ibmpc/mda.h
  ibmpc/parallel_port.cpp
  ibmpc/parallel_port.h
  ibmpc/serial_mouse.cpp
  ibmpc/serial_mouse.h
  ibmpc/serial_port.cpp
  ibmpc/sound_cards.cpp
  ibmpc/serial_port.h
  ibmpc/tandy286_board.cpp
  ibmpc/tandy286_board.h
  ibmpc/time.h)
target_link_libraries(vitrine_ibmpc PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_ibmpc)
target_link_libraries(vitrine_cores PRIVATE vitrine_ibmpc)
target_link_libraries(vitrine_cores PRIVATE vitrine_m20)

vitrine_add_moira(vitrine_moira_ql vitrine::cores::ql
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_ql STATIC
  ql/ipc.cpp
  ql/ipc.h
  ql/keyboard.cpp
  ql/keyboard.h
  ql/media.cpp
  ql/media.h
  ql/ql.cpp
  ql/ql.h
  ql/trump_card.cpp
  ql/trump_card.h
  ql/zx8301.cpp
  ql/zx8301.h
  ql/zx8302.cpp
  ql/zx8302.h)
target_link_libraries(vitrine_ql PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_moira_ql)
vitrine_target_defaults(vitrine_ql)
target_link_libraries(vitrine_cores PRIVATE vitrine_ql)

vitrine_add_moira(vitrine_moira_mac vitrine::cores::mac
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
vitrine_add_moira(vitrine_moira_mac2 vitrine::cores::mac2
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
vitrine_add_moira(vitrine_moira_maclc vitrine::cores::maclc
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
vitrine_add_moira(vitrine_moira_macportable vitrine::cores::macportable
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
vitrine_add_moira(vitrine_moira_macquadra vitrine::cores::macquadra
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_mac_parts STATIC
  mac/colour_roms.cpp
  mac/colour_roms.h
  mac/keyboard.cpp
  mac/keyboard.h
  mac/storage.cpp
  mac/storage.h)
target_link_libraries(vitrine_mac_parts PUBLIC vitrine::emu vitrine::devices)
vitrine_target_defaults(vitrine_mac_parts)
# The machines with a 68020 or 68030, apart because each copy of the processor has its own definitions.
add_library(vitrine_mac_colour STATIC
  mac/board.h
  mac/colour_mac.cpp
  mac/colour_mac.h
  mac/display.cpp
  mac/display.h)
target_link_libraries(vitrine_mac_colour PUBLIC vitrine::emu PRIVATE vitrine_mac_parts vitrine_moira_mac2)
vitrine_target_defaults(vitrine_mac_colour)
add_library(vitrine_mac_lc STATIC
  mac/board.h
  mac/lc_mac.cpp
  mac/lc_mac.h)
target_link_libraries(vitrine_mac_lc PUBLIC vitrine::emu PRIVATE vitrine_mac_parts vitrine_moira_maclc)
vitrine_target_defaults(vitrine_mac_lc)
add_library(vitrine_mac_portable STATIC
  mac/board.h
  mac/portable_mac.cpp
  mac/portable_mac.h)
target_link_libraries(vitrine_mac_portable PUBLIC vitrine::emu PRIVATE vitrine_mac_parts vitrine_moira_macportable)
vitrine_target_defaults(vitrine_mac_portable)
add_library(vitrine_mac_quadra STATIC
  mac/board.h
  mac/quadra_mac.cpp
  mac/quadra_mac.h)
target_link_libraries(vitrine_mac_quadra PUBLIC vitrine::emu PRIVATE vitrine_mac_parts vitrine_moira_macquadra)
vitrine_target_defaults(vitrine_mac_quadra)
add_library(vitrine_mac STATIC
  mac/mac.cpp
  mac/mac.h
  mac/sound.cpp
  mac/sound.h)
target_link_libraries(vitrine_mac PUBLIC vitrine::emu PRIVATE vitrine_mac_parts vitrine_mac_colour vitrine_mac_lc
                      vitrine_mac_portable vitrine_mac_quadra
  vitrine_moira_mac)
vitrine_target_defaults(vitrine_mac)
target_link_libraries(vitrine_cores PRIVATE vitrine_mac)

vitrine_add_moira(vitrine_moira_lisa vitrine::cores::lisa
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_lisa STATIC
  lisa/keyboard.cpp
  lisa/keyboard.h
  lisa/lisa.cpp
  lisa/lisa.h
  lisa/mmu.cpp
  lisa/mmu.h
  lisa/sound.cpp
  lisa/sound.h
  lisa/storage.cpp
  lisa/storage.h
  lisa/video.cpp
  lisa/video.h)
target_link_libraries(vitrine_lisa PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_moira_lisa)
vitrine_target_defaults(vitrine_lisa)
target_link_libraries(vitrine_cores PRIVATE vitrine_lisa)

add_library(vitrine_archimedes STATIC
  archimedes/floppy.cpp
  archimedes/floppy.h
  archimedes/keyboard.cpp
  archimedes/keyboard.h
  archimedes/archimedes.cpp
  archimedes/archimedes.h
  archimedes/cmos.cpp
  archimedes/cmos.h
  archimedes/firmware.inc
  archimedes/vidc.cpp
  archimedes/vidc.h
  archimedes/ioc.cpp
  archimedes/ioc.h
  archimedes/memc.cpp
  archimedes/memc.h)
target_link_libraries(vitrine_archimedes PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_archimedes)
target_link_libraries(vitrine_cores PRIVATE vitrine_archimedes)

add_library(vitrine_riscpc STATIC
  riscpc/board.cpp
  riscpc/board.h
  riscpc/iomd.cpp
  riscpc/iomd.h
  riscpc/keyboard.cpp
  riscpc/keyboard.h
  riscpc/riscpc.cpp
  riscpc/riscpc.h
  riscpc/storage.cpp
  riscpc/storage.h
  riscpc/super_io.cpp
  riscpc/super_io.h
  riscpc/time.h
  riscpc/vidc20.cpp
  riscpc/vidc20.h)
target_link_libraries(vitrine_riscpc PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_archimedes)
vitrine_target_defaults(vitrine_riscpc)
target_link_libraries(vitrine_cores PRIVATE vitrine_riscpc)

add_library(vitrine_acornsys STATIC
  acornsys/acornsys.cpp
  acornsys/acornsys.h
  acornsys/front_panel.cpp
  acornsys/front_panel.h
  acornsys/keyboard.cpp
  acornsys/keyboard.h
  acornsys/machine.cpp
  acornsys/machine.h)
target_link_libraries(vitrine_acornsys PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_acornsys)
target_link_libraries(vitrine_cores PRIVATE vitrine_acornsys)

add_library(vitrine_pc6001 STATIC pc6001/cassette.cpp pc6001/cassette.h pc6001/internal_disk.cpp
  pc6001/internal_disk.h pc6001/pc6001.cpp pc6001/pc6001.h pc6001/firmware.inc)
target_link_libraries(vitrine_pc6001 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_pc6001)
target_link_libraries(vitrine_cores PRIVATE vitrine_pc6001)
add_library(vitrine_microtan STATIC
  microtan/firmware.cpp
  microtan/firmware.h
  microtan/keyboard.cpp
  microtan/keyboard.h
  microtan/microtan.cpp
  microtan/microtan.h)
target_link_libraries(vitrine_microtan PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_microtan)
target_link_libraries(vitrine_cores PRIVATE vitrine_microtan)

add_library(vitrine_osi STATIC
  osi/cassette.cpp
  osi/cassette.h
  osi/firmware.h
  osi/keyboard.cpp
  osi/keyboard.h
  osi/osi.cpp
  osi/osi.h
  osi/video.cpp
  osi/video.h)
target_link_libraries(vitrine_osi PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_osi)

add_library(vitrine_hector STATIC
  hector/hector.cpp
  hector/hector.h
  hector/keyboard.cpp
  hector/keyboard.h
  hector/video.cpp
  hector/video.h)
target_link_libraries(vitrine_hector PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_hector)

target_link_libraries(vitrine_cores PUBLIC vitrine::emu PRIVATE vitrine_poly1 vitrine_cortex vitrine_triton vitrine_applix vitrine_pegasus vitrine_dai vitrine_testcore vitrine_zxspectrum vitrine_jukebox_core vitrine_samcoupe vitrine_amstradcpc vitrine_bbcmicro vitrine_c64 vitrine_mtx vitrine_msx vitrine_oric vitrine_atari800 vitrine_dragon vitrine_thomson vitrine_c16 vitrine_vic20 vitrine_electron vitrine_zx80 vitrine_zx81 vitrine_apple1 vitrine_apple2 vitrine_apple3 vitrine_apple2gs vitrine_pet vitrine_cbm2 vitrine_c128 vitrine_atom vitrine_einstein vitrine_osborne vitrine_kaypro vitrine_qx10 vitrine_m5 vitrine_enterprise vitrine_pcw vitrine_svi vitrine_sorcerer vitrine_trs80 vitrine_jupace vitrine_vtech vitrine_lynx vitrine_aquarius vitrine_cgenie vitrine_vg5000 vitrine_p2000t vitrine_galaksija vitrine_super80 vitrine_microbee vitrine_sc3000 vitrine_radio86rk vitrine_pv2000 vitrine_nascom vitrine_crvision vitrine_x1 vitrine_pc88 vitrine_fm7 vitrine_mz2500 vitrine_kc85 vitrine_amiga vitrine_osi vitrine_hector vitrine_primo vitrine_z1013 vitrine_z88 vitrine_m100 vitrine_tutor vitrine_kc87 vitrine_specialist vitrine_lviv vitrine_orion128 vitrine_bk vitrine_newbrain vitrine_vector06 vitrine_pmd85 vitrine_pasopia vitrine_dragonbeta)
add_library(vitrine_homelab STATIC
  homelab/common.cpp
  homelab/common.h
  homelab/homelab.cpp
  homelab/homelab.h
  homelab/homelab2.cpp
  homelab/homelab3.cpp
  homelab/keyboard.cpp
  homelab/keyboard.h)
target_link_libraries(vitrine_homelab PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_homelab)

add_library(vitrine_mpf2 STATIC
  mpf2/keyboard.cpp
  mpf2/keyboard.h
  mpf2/mpf2.cpp
  mpf2/mpf2.h
  mpf2/printer.h)
target_link_libraries(vitrine_mpf2 PUBLIC vitrine::emu PRIVATE vitrine_apple3 vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_mpf2)

add_library(vitrine_orao STATIC
  orao/keyboard.cpp
  orao/keyboard.h
  orao/orao.cpp
  orao/orao.h)
target_link_libraries(vitrine_orao PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_orao)

target_link_libraries(vitrine_cores PRIVATE vitrine_homelab vitrine_mpf2 vitrine_orao vitrine_fm11 vitrine_dragonbeta)
target_link_libraries(vitrine_cores PUBLIC vitrine::emu PRIVATE vitrine_nc100 vitrine_px8 vitrine_px4 vitrine_x07 vitrine_poly1 vitrine_cortex vitrine_triton vitrine_applix vitrine_pegasus vitrine_dai vitrine_testcore vitrine_zxspectrum vitrine_jukebox_core vitrine_samcoupe vitrine_amstradcpc vitrine_bbcmicro vitrine_c64 vitrine_mtx vitrine_msx vitrine_oric vitrine_atari800 vitrine_dragon vitrine_thomson vitrine_c16 vitrine_vic20 vitrine_electron vitrine_zx80 vitrine_zx81 vitrine_apple1 vitrine_apple2 vitrine_apple3 vitrine_apple2gs vitrine_pet vitrine_cbm2 vitrine_c128 vitrine_atom vitrine_einstein vitrine_osborne vitrine_kaypro vitrine_qx10 vitrine_m5 vitrine_enterprise vitrine_pcw vitrine_svi vitrine_sorcerer vitrine_trs80 vitrine_jupace vitrine_vtech vitrine_lynx vitrine_aquarius vitrine_cgenie vitrine_vg5000 vitrine_p2000t vitrine_galaksija vitrine_super80 vitrine_microbee vitrine_sc3000 vitrine_radio86rk vitrine_pv2000 vitrine_nascom vitrine_crvision vitrine_x1 vitrine_pc88 vitrine_fm7 vitrine_mz2500 vitrine_kc85 vitrine_amiga vitrine_osi vitrine_hector vitrine_primo vitrine_z1013 vitrine_z88 vitrine_m100 vitrine_tutor vitrine_kc87 vitrine_specialist vitrine_lviv vitrine_orion128 vitrine_bk vitrine_newbrain vitrine_vector06 vitrine_pmd85 vitrine_pasopia vitrine_dragonbeta)
target_link_libraries(vitrine_cores PUBLIC vitrine::emu PRIVATE vitrine_c65 vitrine_mega65 vitrine_poly1 vitrine_cortex vitrine_triton vitrine_applix vitrine_pegasus vitrine_dai vitrine_testcore vitrine_zxspectrum vitrine_jukebox_core vitrine_samcoupe vitrine_amstradcpc vitrine_bbcmicro vitrine_c64 vitrine_mtx vitrine_msx vitrine_oric vitrine_atari800 vitrine_dragon vitrine_thomson vitrine_c16 vitrine_vic20 vitrine_electron vitrine_zx80 vitrine_zx81 vitrine_apple1 vitrine_apple2 vitrine_apple3 vitrine_apple2gs vitrine_pet vitrine_cbm2 vitrine_c128 vitrine_atom vitrine_einstein vitrine_osborne vitrine_kaypro vitrine_qx10 vitrine_m5 vitrine_enterprise vitrine_pcw vitrine_svi vitrine_sorcerer vitrine_trs80 vitrine_jupace vitrine_vtech vitrine_lynx vitrine_aquarius vitrine_cgenie vitrine_vg5000 vitrine_p2000t vitrine_galaksija vitrine_super80 vitrine_microbee vitrine_sc3000 vitrine_radio86rk vitrine_pv2000 vitrine_nascom vitrine_crvision vitrine_x1 vitrine_pc88 vitrine_fm7 vitrine_mz2500 vitrine_kc85 vitrine_amiga vitrine_osi vitrine_hector vitrine_primo vitrine_z1013 vitrine_z88 vitrine_m100 vitrine_tutor vitrine_kc87 vitrine_specialist vitrine_lviv vitrine_orion128 vitrine_bk vitrine_newbrain vitrine_vector06 vitrine_pmd85 vitrine_pasopia vitrine_dragonbeta)
target_link_libraries(vitrine_cores PRIVATE vitrine_phc25 vitrine_rx78 vitrine_smc777 vitrine_fp1100 vitrine_multi8 vitrine_vip vitrine_elf2 vitrine_telmac vitrine_comx35 vitrine_pecom vitrine_tmc600 vitrine_dragonbeta vitrine_jr100 vitrine_jr200 vitrine_basicmaster vitrine_bml3)
target_link_libraries(vitrine_cores PRIVATE vitrine_xerox820 vitrine_zorba vitrine_bondwell vitrine_attache vitrine_v1050 vitrine_rc702 vitrine_idpartner vitrine_ampro vitrine_pcw16)
target_link_libraries(vitrine_cores PRIVATE vitrine_iq151 vitrine_ondra vitrine_juku vitrine_a5105)
target_link_libraries(vitrine_cores PRIVATE vitrine_tiki100 vitrine_alphatronic vitrine_rm380z vitrine_rm480z)
target_link_libraries(vitrine_cores PRIVATE vitrine_husky vitrine_psion2)
target_link_libraries(vitrine_cores PRIVATE vitrine_trs80m2 vitrine_astrocade vitrine_apf vitrine_compucolor vitrine_videobrain vitrine_abc80 vitrine_abc800 vitrine_hx20 vitrine_segaai vitrine_spc1000 vitrine_mc1000 vitrine_bit90 vitrine_aquariusplus vitrine_poisk vitrine_mbc55x vitrine_rainbow vitrine_dream6800 vitrine_swtpc vitrine_altair680 vitrine_pyldin vitrine_horizon vitrine_poly88 vitrine_cromemco vitrine_gigatron vitrine_cc40 vitrine_ti74 vitrine_laser500 vitrine_excalibur64)
target_link_libraries(vitrine_cores PRIVATE vitrine_specnext vitrine_tiki100 vitrine_alphatronic vitrine_rm380z vitrine_rm480z)
target_link_libraries(vitrine_cores PRIVATE vitrine_nabu)
target_link_libraries(vitrine_cores PRIVATE vitrine_pk8000)
vitrine_target_defaults(vitrine_cores)
target_link_libraries(vitrine_cores PRIVATE vitrine_adam)
add_library(vitrine_apricot STATIC
  apricot/apricot.cpp
  apricot/apricot.h
  apricot/f1.cpp
  apricot/f1.h
  apricot/f1_keyboard.cpp
  apricot/f1_keyboard.h
  apricot/keyboard.cpp
  apricot/keyboard.h
  apricot/portable.cpp
  apricot/portable.h
  apricot/winchester.cpp
  apricot/winchester.h)
target_link_libraries(vitrine_apricot PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_apricot)
target_link_libraries(vitrine_cores PRIVATE vitrine_apricot)

add_library(vitrine_victor9000 STATIC
  victor9000/drive_slot.cpp
  victor9000/drive_slot.h
  victor9000/floppy.cpp
  victor9000/floppy.h
  victor9000/keyboard.cpp
  victor9000/keyboard.h
  victor9000/via_rest.h
  victor9000/victor9000.cpp
  victor9000/victor9000.h)
target_link_libraries(vitrine_victor9000 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_victor9000)
target_link_libraries(vitrine_cores PRIVATE vitrine_victor9000)

add_library(vitrine_z100 STATIC
  z100/keyboard.cpp
  z100/keyboard.h
  z100/video.cpp
  z100/video.h
  z100/z100.cpp
  z100/z100.h)
target_link_libraries(vitrine_z100 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_z100)
target_link_libraries(vitrine_cores PRIVATE vitrine_z100)

add_library(vitrine_tsconf STATIC
  tsconf/dma.h
  tsconf/gluk_clock.h
  tsconf/key_map.h
  tsconf/tsconf.cpp
  tsconf/tsconf.h
  tsconf/video.cpp
  tsconf/video.h)
target_link_libraries(vitrine_tsconf PUBLIC vitrine::emu
  PRIVATE vitrine_cores_shared vitrine_ibmpc vitrine_sprinter vitrine::devices)
vitrine_target_defaults(vitrine_tsconf)
target_link_libraries(vitrine_cores PRIVATE vitrine_tsconf)

add_library(vitrine_octopus STATIC
  octopus/keyboard.cpp
  octopus/keyboard.h
  octopus/octopus.cpp
  octopus/octopus.h
  octopus/video.cpp
  octopus/video.h)
target_link_libraries(vitrine_octopus PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_octopus)
target_link_libraries(vitrine_cores PRIVATE vitrine_octopus)

add_library(vitrine_nimbus STATIC
  nimbus/keyboard.cpp
  nimbus/keyboard.h
  nimbus/nimbus.cpp
  nimbus/nimbus.h
  nimbus/peripheral_controller.cpp
  nimbus/peripheral_controller.h
  nimbus/storage.cpp
  nimbus/storage.h
  nimbus/video.cpp
  nimbus/video.h)
target_link_libraries(vitrine_nimbus PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_nimbus)
target_link_libraries(vitrine_cores PRIVATE vitrine_nimbus)

add_library(vitrine_mindset STATIC
  mindset/coprocessor.cpp
  mindset/coprocessor.h
  mindset/display.cpp
  mindset/display.h
  mindset/keyboard.cpp
  mindset/keyboard.h
  mindset/mindset.cpp
  mindset/mindset.h)
target_link_libraries(vitrine_mindset PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_mindset)
target_link_libraries(vitrine_cores PRIVATE vitrine_mindset)

add_library(vitrine_compis STATIC
  compis/compis.cpp
  compis/compis.h
  compis/keyboard.cpp
  compis/keyboard.h
  compis/video.cpp
  compis/video.h)
target_link_libraries(vitrine_compis PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_compis)
target_link_libraries(vitrine_cores PRIVATE vitrine_compis)

add_library(vitrine_yes STATIC
  yes/keyboard.cpp
  yes/keyboard.h
  yes/video.cpp
  yes/video.h
  yes/yes.cpp
  yes/yes.h)
target_link_libraries(vitrine_yes PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_yes)
target_link_libraries(vitrine_cores PRIVATE vitrine_yes vitrine_altair vitrine_heathkit vitrine_sol20)
target_link_libraries(vitrine_cores PRIVATE vitrine_ut88)
target_link_libraries(vitrine_cores PRIVATE vitrine_a5105 vitrine_agat vitrine_juku vitrine_korvet vitrine_uknc vitrine_dvk)
add_library(vitrine_mz80b STATIC
  mz80b/keyboard.cpp
  mz80b/keyboard.h
  mz80b/mz80b.cpp
  mz80b/mz80b.h)
target_link_libraries(vitrine_mz80b PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_mz)
vitrine_target_defaults(vitrine_mz80b)
target_link_libraries(vitrine_cores PRIVATE vitrine_mz vitrine_mz80b vitrine_mc10 vitrine_tvc)
add_library(vitrine_geneve STATIC
  geneve/disks.h
  geneve/gate_array.cpp
  geneve/gate_array.h
  geneve/geneve.cpp
  geneve/geneve.h)
target_link_libraries(vitrine_geneve PUBLIC vitrine::emu PRIVATE vitrine_ti99 vitrine_ibmpc vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_geneve)
add_library(vitrine_ti998 STATIC
  ti998/keyboard.cpp
  ti998/keyboard.h
  ti998/mapper.h
  ti998/slots.h
  ti998/ti998.cpp
  ti998/ti998.h)
target_link_libraries(vitrine_ti998 PUBLIC vitrine::emu PRIVATE vitrine_ti99 vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_ti998)
target_link_libraries(vitrine_cores PRIVATE vitrine_ti998)
add_library(vitrine_ti992 STATIC
  ti992/keyboard.cpp
  ti992/keyboard.h
  ti992/picture.h
  ti992/ti992.cpp
  ti992/ti992.h)
target_link_libraries(vitrine_ti992 PUBLIC vitrine::emu PRIVATE vitrine_ti99 vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_ti992)
target_link_libraries(vitrine_cores PRIVATE vitrine_ti992)
target_link_libraries(vitrine_cores PRIVATE vitrine_geneve vitrine_ti99 vitrine_exl100 vitrine_mz2500)
add_library(vitrine_mz2500 STATIC
  mz2500/keyboard.cpp
  mz2500/keyboard.h
  mz2500/video.cpp
  mz2500/video.h
  mz2500/mz2500.cpp
  mz2500/mz2500.h)
target_link_libraries(vitrine_mz2500 PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_mz)
vitrine_target_defaults(vitrine_mz2500)
add_library(vitrine_x16 STATIC
  x16/i2c_bus.cpp
  x16/i2c_bus.h
  x16/keyboard.cpp
  x16/keyboard.h
  x16/media.cpp
  x16/media.h
  x16/programs.cpp
  x16/programs.h
  x16/smc.cpp
  x16/smc.h
  x16/x16.cpp
  x16/x16.h)
target_link_libraries(vitrine_x16 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_x16)
target_link_libraries(vitrine_cores PRIVATE vitrine_x16)

# The single-board computers: a core each, over one drawn board with its digits, lamps and keys.
add_library(vitrine_boards STATIC
  boards/aim_printer.h
  boards/board_machine.cpp
  boards/board_machine.h
  boards/drawing.cpp
  boards/drawing.h
  boards/kim_receiver.h
  boards/panel.cpp
  boards/panel.h
  boards/kim1.cpp
  boards/kim1.h
  boards/sym1.cpp
  boards/sym1.h
  boards/aim65.cpp
  boards/aim65.h
  boards/tec1.cpp
  boards/tec1.h
  boards/et3400.cpp
  boards/et3400.h
  boards/pmi80.cpp
  boards/pmi80.h
  boards/lc80.cpp
  boards/lc80.h
  boards/mpf1.cpp
  boards/mpf1.h
  boards/mpf1p.cpp
  boards/mpf1p.h
  boards/mpf_add_ons.h
  boards/mtp_printer.h
  boards/mk14.cpp
  boards/mk14.h
  boards/instructor50.cpp
  boards/instructor50.h)
target_link_libraries(vitrine_boards PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_boards)
target_link_libraries(vitrine_cores PRIVATE vitrine_boards)

add_library(vitrine_dmv STATIC
  dmv/card8088.h
  dmv/dmv.cpp
  dmv/dmv.h
  dmv/keyboard.cpp
  dmv/keyboard.h
  dmv/video.cpp
  dmv/video.h)
target_link_libraries(vitrine_dmv PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_dmv)

add_library(vitrine_tandy2000 STATIC
  tandy2000/tandy2000.cpp
  tandy2000/tandy2000.h
  tandy2000/video.cpp
  tandy2000/video.h)
target_link_libraries(vitrine_tandy2000 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine_ibmpc vitrine::devices)
vitrine_target_defaults(vitrine_tandy2000)
target_link_libraries(vitrine_cores PRIVATE vitrine_dmv vitrine_tandy2000)

# Hewlett-Packard's Series 80: the HP-85.
add_library(vitrine_hp85 STATIC
  hp85/disk_slot.h
  hp85/hp85.cpp
  hp85/hp85.h
  hp85/printer.h
  hp85/tape_slot.h)
target_link_libraries(vitrine_hp85 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_hp85)

add_library(vitrine_altair680 STATIC
  altair/acia_port.cpp
  altair/acia_port.h
  altair680/altair680.cpp
  altair680/altair680.h)
target_link_libraries(vitrine_altair680 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_altair680)

add_library(vitrine_swtpc STATIC
  altair/acia_port.cpp
  altair/acia_port.h
  swtpc/swtpc.cpp
  swtpc/swtpc.h)
target_link_libraries(vitrine_swtpc PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_swtpc)

add_library(vitrine_jr100 STATIC
  jr100/jr100.cpp
  jr100/jr100.h
  jr100/keyboard.cpp
  jr100/keyboard.h
  jr100/tape_loader.cpp
  jr100/tape_loader.h)
target_link_libraries(vitrine_jr100 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_jr100)

add_library(vitrine_jr200 STATIC
  jr200/jr200.cpp
  jr200/jr200.h
  jr200/keyboard.cpp
  jr200/keyboard.h
  jr200/keyboard_processor.cpp
  jr200/keyboard_processor.h
  jr200/tape_loader.cpp
  jr200/tape_loader.h)
target_link_libraries(vitrine_jr200 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_jr200)

add_library(vitrine_basicmaster STATIC
  basicmaster/basicmaster.cpp
  basicmaster/basicmaster.h
  basicmaster/keyboard.cpp
  basicmaster/keyboard.h
  basicmaster/tape_input.cpp
  basicmaster/tape_input.h)
target_link_libraries(vitrine_basicmaster PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_basicmaster)

add_library(vitrine_bml3 STATIC
  bml3/bml3.cpp
  bml3/bml3.h
  bml3/keyboard.cpp
  bml3/keyboard.h
  bml3/s1_board.cpp
  bml3/s1_board.h
  bml3/s1_picture.cpp
  bml3/s1_picture.h
  bml3/tape_line.cpp
  bml3/tape_line.h
  bml3/video.cpp
  bml3/video.h)
target_link_libraries(vitrine_bml3 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_bml3)

add_library(vitrine_bk STATIC
  bk/bk.cpp
  bk/bk.h
  bk/keyboard.cpp
  bk/keyboard.h)
target_link_libraries(vitrine_bk PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_bk)

add_library(vitrine_lviv STATIC
  lviv/keyboard.cpp
  lviv/keyboard.h
  lviv/lviv.cpp
  lviv/lviv.h
  lviv/lvt.cpp
  lviv/lvt.h)
target_link_libraries(vitrine_lviv PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_lviv)

add_library(vitrine_abc80 STATIC
  abc80/abc80.cpp
  abc80/abc80.h
  abc80/keyboard.cpp
  abc80/keyboard.h
  abc80/video.cpp
  abc80/video.h)
target_link_libraries(vitrine_abc80 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_abc80)

add_library(vitrine_abc800 STATIC
  abc800/abc800.cpp
  abc800/abc800.h
  abc800/keyboard.cpp
  abc800/keyboard.h
  abc800/video.cpp
  abc800/video.h)
target_link_libraries(vitrine_abc800 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_abc800)

add_library(vitrine_ut88 STATIC
  ut88/keyboard.cpp
  ut88/keyboard.h
  ut88/led_board.cpp
  ut88/led_board.h
  ut88/models.cpp
  ut88/models.h
  ut88/quasi_disk.cpp
  ut88/quasi_disk.h
  ut88/tape.cpp
  ut88/tape.h
  ut88/text_machine.cpp
  ut88/text_machine.h
  ut88/ut88.cpp
  ut88/ut88.h)
target_link_libraries(vitrine_ut88 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::common vitrine::devices)
vitrine_target_defaults(vitrine_ut88)
add_library(vitrine_apple1 STATIC
  apple1/apple1.cpp
  apple1/apple1.h
  apple1/cassette_interface.cpp
  apple1/cassette_interface.h
  apple1/keyboard.cpp
  apple1/keyboard.h
  apple1/terminal.cpp
  apple1/terminal.h)
target_link_libraries(vitrine_apple1 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_apple1)

add_library(vitrine_apple3 STATIC
  apple3/apple3.cpp
  apple3/apple3.h
  apple3/disk_drives.cpp
  apple3/disk_drives.h
  apple3/game_port.cpp
  apple3/game_port.h
  apple3/keyboard.cpp
  apple3/keyboard.h
  apple3/memory.cpp
  apple3/memory.h
  apple3/video.cpp
  apple3/video.h)
target_link_libraries(vitrine_apple3 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_apple3)

add_library(vitrine_spc1000 STATIC
  spc1000/keyboard.cpp
  spc1000/keyboard.h
  spc1000/spc1000.cpp
  spc1000/spc1000.h
  spc1000/spc1500.cpp
  spc1000/spc1500.h
  spc1000/spc1500_video.cpp
  spc1000/spc1500_video.h)
target_link_libraries(vitrine_spc1000 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_spc1000)

add_library(vitrine_excalibur64 STATIC
  excalibur64/excalibur64.cpp
  excalibur64/excalibur64.h
  excalibur64/keyboard.cpp
  excalibur64/keyboard.h)
target_link_libraries(vitrine_excalibur64 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_excalibur64)

add_library(vitrine_laser500 STATIC
  laser500/disk_unit.cpp
  laser500/disk_unit.h
  laser500/keyboard.cpp
  laser500/keyboard.h
  laser500/laser500.cpp
  laser500/laser500.h)
target_link_libraries(vitrine_laser500 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_laser500)

add_library(vitrine_aquariusplus STATIC
  aquariusplus/aquariusplus.cpp
  aquariusplus/aquariusplus.h
  aquariusplus/built_in_files.cpp
  aquariusplus/built_in_files.h
  aquariusplus/coprocessor.cpp
  aquariusplus/coprocessor.h
  aquariusplus/keyboard.cpp
  aquariusplus/keyboard.h
  aquariusplus/programs.cpp
  aquariusplus/programs.h
  aquariusplus/video.cpp
  aquariusplus/video.h)
target_link_libraries(vitrine_aquariusplus PUBLIC vitrine::emu
  PRIVATE vitrine_cores_shared vitrine_aquarius vitrine::devices)
vitrine_target_defaults(vitrine_aquariusplus)

add_library(vitrine_rainbow STATIC
  ibmpc/serial_mouse.cpp
  ibmpc/serial_mouse.h
  rainbow/graphics.cpp
  rainbow/graphics.h
  rainbow/keyboard.cpp
  rainbow/keyboard.h
  rainbow/rainbow.cpp
  rainbow/rainbow.h
  rainbow/video.cpp
  rainbow/video.h)
target_link_libraries(vitrine_rainbow PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_rainbow)

add_library(vitrine_mbc55x STATIC
  mbc55x/keyboard.cpp
  mbc55x/keyboard.h
  mbc55x/machine.cpp
  mbc55x/machine.h
  mbc55x/mbc55x.cpp
  mbc55x/mbc55x.h)
target_link_libraries(vitrine_mbc55x PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_mbc55x)

add_library(vitrine_poisk STATIC
  poisk/keyboard.cpp
  poisk/keyboard.h
  poisk/machines.h
  poisk/ms1502.cpp
  poisk/poisk.cpp
  poisk/poisk.h
  poisk/poisk1.cpp
  poisk/soviet_pc.h)
target_link_libraries(vitrine_poisk PUBLIC vitrine::emu PRIVATE vitrine_ibmpc vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_poisk)

add_library(vitrine_bit90 STATIC
  bit90/bit90.cpp
  bit90/bit90.h
  bit90/keyboard.cpp
  bit90/keyboard.h)
target_link_libraries(vitrine_bit90 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_bit90)

add_library(vitrine_mc1000 STATIC
  mc1000/keyboard.cpp
  mc1000/keyboard.h
  mc1000/mc1000.cpp
  mc1000/mc1000.h)
target_link_libraries(vitrine_mc1000 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_mc1000)

add_library(vitrine_phc25 STATIC
  phc25/keyboard.cpp
  phc25/keyboard.h
  phc25/phc25.cpp
  phc25/phc25.h
  phc25/video.cpp
  phc25/video.h)
target_link_libraries(vitrine_phc25 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_phc25)

add_library(vitrine_rx78 STATIC
  rx78/keyboard.cpp
  rx78/keyboard.h
  rx78/rx78.cpp
  rx78/rx78.h
  rx78/video.cpp
  rx78/video.h)
target_link_libraries(vitrine_rx78 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_rx78)

add_library(vitrine_smc777 STATIC
  smc777/keyboard.cpp
  smc777/keyboard.h
  smc777/smc777.cpp
  smc777/smc777.h
  smc777/video.cpp
  smc777/video.h)
target_link_libraries(vitrine_smc777 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_smc777)

add_library(vitrine_fp1100 STATIC
  fp1100/fp1100.cpp
  fp1100/fp1100.h
  fp1100/keyboard.cpp
  fp1100/keyboard.h
  fp1100/second_processor.cpp
  fp1100/second_processor.h
  fp1100/tape_interface.cpp
  fp1100/tape_interface.h
  fp1100/video.cpp
  fp1100/video.h)
target_link_libraries(vitrine_fp1100 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_fp1100)

add_library(vitrine_multi8 STATIC
  multi8/keyboard.cpp
  multi8/keyboard.h
  multi8/multi8.cpp
  multi8/multi8.h
  multi8/tape_line.cpp
  multi8/tape_line.h
  multi8/video.cpp
  multi8/video.h)
target_link_libraries(vitrine_multi8 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_multi8)
add_library(vitrine_poly1 STATIC
  poly1/disks.cpp
  poly1/disks.h
  poly1/keyboard.cpp
  poly1/keyboard.h
  poly1/picture.cpp
  poly1/picture.h
  poly1/poly1.cpp
  poly1/poly1.h
  poly1/proteus.cpp
  poly1/proteus.h)
target_link_libraries(vitrine_poly1 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_poly1)

add_library(vitrine_cortex STATIC
  cortex/cortex.cpp
  cortex/cortex.h
  cortex/disk_unit.cpp
  cortex/disk_unit.h
  cortex/keyboard.cpp
  cortex/keyboard.h
  cortex/tape_modem.cpp
  cortex/tape_modem.h)
target_link_libraries(vitrine_cortex PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_cortex)

add_library(vitrine_triton STATIC
  triton/keyboard.cpp
  triton/keyboard.h
  triton/tape_port.cpp
  triton/tape_port.h
  triton/triton.cpp
  triton/triton.h)
target_link_libraries(vitrine_triton PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_triton)

vitrine_add_moira(vitrine_moira_applix vitrine::cores::applix
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_applix STATIC
  applix/applix.cpp
  applix/applix.h
  applix/disk_card.cpp
  applix/disk_card.h
  applix/keyboard_line.cpp
  applix/keyboard_line.h
  applix/video.cpp
  applix/video.h)
target_link_libraries(vitrine_applix PUBLIC vitrine::emu
  PRIVATE vitrine_cores_shared vitrine_ibmpc vitrine::devices vitrine_moira_applix)
vitrine_target_defaults(vitrine_applix)

add_library(vitrine_pegasus STATIC
  pegasus/keyboard.cpp
  pegasus/keyboard.h
  pegasus/pegasus.cpp
  pegasus/pegasus.h)
target_link_libraries(vitrine_pegasus PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_pegasus)

add_library(vitrine_dai STATIC
  dai/dai.cpp
  dai/dai.h
  dai/keyboard.cpp
  dai/keyboard.h
  dai/sound.cpp
  dai/sound.h
  dai/video.cpp
  dai/video.h)
target_link_libraries(vitrine_dai PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_dai)

add_library(vitrine_primo STATIC
  primo/colour_adapter.cpp
  primo/colour_adapter.h
  primo/joystick.cpp
  primo/joystick.h
  primo/keyboard.cpp
  primo/keyboard.h
  primo/primo.cpp
  primo/primo.h
  primo/tape_files.cpp
  primo/tape_files.h)
target_link_libraries(vitrine_primo PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_primo)

add_library(vitrine_orion128 STATIC
  orion128/keyboard.cpp
  orion128/keyboard.h
  orion128/orion128.cpp
  orion128/orion128.h)
target_link_libraries(vitrine_orion128 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_orion128)

add_library(vitrine_agat STATIC
  agat/agat.cpp
  agat/agat.h
  agat/disks.cpp
  agat/disks.h
  agat/keyboard.cpp
  agat/keyboard.h
  agat/video.cpp
  agat/video.h)
target_link_libraries(vitrine_agat PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_agat)

add_library(vitrine_uknc STATIC
  uknc/channels.h
  uknc/display.cpp
  uknc/display.h
  uknc/keyboard.cpp
  uknc/keyboard.h
  uknc/timer.h
  uknc/uknc.cpp
  uknc/uknc.h)
target_link_libraries(vitrine_uknc PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_uknc)

add_library(vitrine_dvk STATIC
  dvk/console.cpp
  dvk/console.h
  dvk/disks.cpp
  dvk/disks.h
  dvk/dvk.cpp
  dvk/dvk.h
  dvk/dvk1.cpp
  dvk/dvk1.h
  dvk/graphics.cpp
  dvk/graphics.h
  dvk/ie15.cpp
  dvk/ie15.h
  dvk/ie15_keyboard.cpp
  dvk/ie15_keyboard.h
  dvk/keyboard.cpp
  dvk/keyboard.h
  dvk/roms.cpp
  dvk/roms.h
  dvk/terminal.cpp
  dvk/terminal.h)
target_link_libraries(vitrine_dvk PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_dvk)

add_library(vitrine_korvet STATIC
  korvet/keyboard.cpp
  korvet/keyboard.h
  korvet/korvet.cpp
  korvet/korvet.h)
target_link_libraries(vitrine_korvet PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_korvet)

add_library(vitrine_specialist STATIC
  specialist/keyboard.cpp
  specialist/keyboard.h
  specialist/specialist.cpp
  specialist/specialist.h)
target_link_libraries(vitrine_specialist PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_specialist)

add_library(vitrine_sprinter STATIC
  sprinter/accelerator.h
  sprinter/clock_ram.h
  sprinter/covox_blaster.cpp
  sprinter/covox_blaster.h
  sprinter/drives.cpp
  sprinter/drives.h
  sprinter/input.cpp
  sprinter/input.h
  sprinter/sprinter.cpp
  sprinter/sprinter.h
  sprinter/video.cpp
  sprinter/video.h)
target_link_libraries(vitrine_sprinter PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine_ibmpc vitrine::devices)
vitrine_target_defaults(vitrine_sprinter)

add_library(vitrine_x1 STATIC
  x1/sub_cpu.cpp
  x1/sub_cpu.h
  x1/video.cpp
  x1/video.h
  x1/x1.cpp
  x1/x1.h)
target_link_libraries(vitrine_x1 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_x1)

add_library(vitrine_msx STATIC
  msx/cartridge.cpp
  msx/cartridge.h
  msx/disk.cpp
  msx/disk.h
  msx/known_roms.inc
  msx/keyboard.cpp
  msx/keyboard.h
  msx/msx.cpp
  msx/msx.h
  msx/turbor.cpp
  msx/turbor.h)
target_link_libraries(vitrine_msx PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_msx)

add_library(vitrine_svi STATIC
  svi/disk.cpp
  svi/disk.h
  svi/keyboard.cpp
  svi/keyboard.h
  svi/svi.cpp
  svi/svi.h)
target_link_libraries(vitrine_svi PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_svi)

add_library(vitrine_crvision STATIC
  crvision/cartridge.cpp
  crvision/cartridge.h
  crvision/crvision.cpp
  crvision/crvision.h
  crvision/keyboard.cpp
  crvision/keyboard.h)
target_link_libraries(vitrine_crvision PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_crvision)

add_library(vitrine_sc3000 STATIC
  sc3000/cartridge.cpp
  sc3000/cartridge.h
  sc3000/keyboard.cpp
  sc3000/keyboard.h
  sc3000/sc3000.cpp
  sc3000/sc3000.h
  sc3000/sf7000.cpp
  sc3000/sf7000.h
  sc3000/tape.cpp
  sc3000/tape.h)
target_link_libraries(vitrine_sc3000 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_sc3000)

add_library(vitrine_altair STATIC
  altair/acia_port.cpp
  altair/acia_port.h
  altair/altair.cpp
  altair/altair.h
  altair/disk_drives.cpp
  altair/disk_drives.h
  altair/front_panel.cpp
  altair/front_panel.h
  altair/s100_machine.cpp
  altair/s100_machine.h)
target_link_libraries(vitrine_altair PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_altair)

add_library(vitrine_heathkit STATIC
  heathkit/cassette_card.cpp
  heathkit/cassette_card.h
  heathkit/h17_drives.cpp
  heathkit/h17_drives.h
  heathkit/h89.cpp
  heathkit/h89.h
  heathkit/h8.cpp
  heathkit/h8.h
  heathkit/h8_panel.cpp
  heathkit/h8_panel.h
  heathkit/heathkit.cpp
  heathkit/heathkit.h
  heathkit/serial_console.cpp
  heathkit/serial_console.h)
target_link_libraries(vitrine_heathkit PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_heathkit)

add_library(vitrine_sol20 STATIC
  sol20/keyboard.cpp
  sol20/keyboard.h
  sol20/sol20.cpp
  sol20/sol20.h)
target_link_libraries(vitrine_sol20 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_sol20)

add_library(vitrine_sorcerer STATIC
  sorcerer/keyboard.cpp
  sorcerer/keyboard.h
  sorcerer/micropolis.cpp
  sorcerer/micropolis.h
  sorcerer/sorcerer.cpp
  sorcerer/sorcerer.h)
target_link_libraries(vitrine_sorcerer PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_sorcerer)

add_library(vitrine_cgenie STATIC
  cgenie/cgenie.cpp
  cgenie/cgenie.h
  cgenie/disk.cpp
  cgenie/disk.h
  cgenie/keyboard.cpp
  cgenie/keyboard.h
  cgenie/tape.cpp
  cgenie/tape.h
  cgenie/video.cpp
  cgenie/video.h)
target_link_libraries(vitrine_cgenie PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_cgenie)

add_library(vitrine_trs80 STATIC
  trs80/aster_video.cpp
  trs80/aster_video.h
  trs80/disk.cpp
  trs80/disk.h
  trs80/graphics_board.cpp
  trs80/lnw80_video.cpp
  trs80/graphics_board.h
  trs80/keyboard.cpp
  trs80/keyboard.h
  trs80/max80.cpp
  trs80/max80.h
  trs80/meritum.cpp
  trs80/meritum.h
  trs80/meritum_disk.cpp
  trs80/meritum_disk.h
  trs80/tape.cpp
  trs80/tape.h
  trs80/trs80.cpp
  trs80/trs80.h
  trs80/video.cpp
  trs80/video.h)
target_link_libraries(vitrine_trs80 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_trs80)

add_library(vitrine_trs80m2 STATIC
  trs80m2/keyboard.cpp
  trs80m2/keyboard.h
  trs80m2/trs80m2.cpp
  trs80m2/trs80m2.h)
target_link_libraries(vitrine_trs80m2 PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_trs80m2)

add_library(vitrine_m5 STATIC
  m5/keyboard.cpp
  m5/keyboard.h
  m5/m5.cpp
  m5/m5.h
  m5/m5_tape.cpp
  m5/m5_tape.h)
target_link_libraries(vitrine_m5 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_m5)

add_library(vitrine_pv2000 STATIC
  pv2000/keyboard.cpp
  pv2000/keyboard.h
  pv2000/pv2000.cpp
  pv2000/pv2000.h)
target_link_libraries(vitrine_pv2000 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_pv2000)

add_library(vitrine_zx80 STATIC
  zx80/keyboard.cpp
  zx80/keyboard.h
  zx80/zx_tape.cpp
  zx80/zx_tape.h
  zx80/zx80.cpp
  zx80/zx80.h)
target_link_libraries(vitrine_zx80 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_zx80)

add_library(vitrine_oric STATIC
  oric/keyboard.cpp
  oric/keyboard.h
  oric/machine.cpp
  oric/machine.h
  oric/oric.cpp
  oric/oric.h
  oric/ula.cpp
  oric/ula.h)
target_link_libraries(vitrine_oric PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_oric)

add_library(vitrine_vic20 STATIC
  vic20/banked.cpp
  vic20/cartridge.cpp
  vic20/cartridge.h
  vic20/keyboard.h
  vic20/machine.cpp
  vic20/machine.h
  vic20/media.cpp
  vic20/media.h
  vic20/osk.cpp
  vic20/osk.h
  vic20/vic20.cpp
  vic20/vic20.h)
target_link_libraries(vitrine_vic20 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_vic20)

add_library(vitrine_electron STATIC
  electron/electron.cpp
  electron/electron.h
  electron/keyboard.cpp
  electron/keyboard.h
  electron/machine.cpp
  electron/machine.h)
target_link_libraries(vitrine_electron PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_electron)

add_library(vitrine_atom STATIC
  atom/atom.cpp
  atom/atom.h
  atom/keyboard.cpp
  atom/keyboard.h
  atom/machine.cpp
  atom/machine.h)
target_link_libraries(vitrine_atom PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_atom)

add_library(vitrine_vtech STATIC
  vtech/vtech.cpp
  vtech/vtech.h
  vtech/machine.cpp
  vtech/machine.h
  vtech/disk.cpp
  vtech/disk.h
  vtech/keyboard.cpp
  vtech/keyboard.h
  vtech/tape.cpp
  vtech/tape.h)
target_link_libraries(vitrine_vtech PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_vtech)

add_library(vitrine_apple2 STATIC apple2/apple2.cpp)
target_link_libraries(vitrine_apple2 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_apple2)

add_library(vitrine_apple2gs STATIC
  apple2gs/apple2gs.cpp
  apple2gs/apple2gs.h
  apple2gs/block_disk.cpp
  apple2gs/block_disk.h
  apple2gs/disk_port.cpp
  apple2gs/disk_port.h
  apple2gs/firmware.cpp
  apple2gs/firmware.h
  apple2gs/key_glu.cpp
  apple2gs/key_glu.h
  apple2gs/keyboard.cpp
  apple2gs/keyboard.h
  apple2gs/machine.cpp
  apple2gs/machine.h
  apple2gs/smartport.cpp
  apple2gs/smartport.h
  apple2gs/sound_glu.cpp
  apple2gs/sound_glu.h
  apple2gs/timing.h
  apple2gs/video.cpp
  apple2gs/video.h)
target_link_libraries(vitrine_apple2gs PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_apple2gs)

add_library(vitrine_vg5000 STATIC
  vg5000/keyboard.cpp
  vg5000/keyboard.h
  vg5000/machine.cpp
  vg5000/machine.h
  vg5000/tape.cpp
  vg5000/tape.h
  vg5000/vg5000.cpp
  vg5000/vg5000.h)
target_link_libraries(vitrine_vg5000 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_vg5000)

add_library(vitrine_p2000t STATIC
  p2000t/keyboard.cpp
  p2000t/keyboard.h
  p2000t/machine.cpp
  p2000t/machine.h
  p2000t/mdcr.cpp
  p2000t/mdcr.h
  p2000t/p2000t.cpp
  p2000t/p2000t.h)
target_link_libraries(vitrine_p2000t PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_p2000t)

add_library(vitrine_super80 STATIC
  super80/keyboard.cpp
  super80/keyboard.h
  super80/super80.cpp
  super80/super80.h)
target_link_libraries(vitrine_super80 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_super80)

add_library(vitrine_jupace STATIC
  jupace/deep_thought.cpp
  jupace/deep_thought.h
  jupace/dti.h
  jupace/jupace.cpp
  jupace/jupace.h
  jupace/jupace_tape.cpp
  jupace/jupace_tape.h
  jupace/keyboard.cpp
  jupace/keyboard.h)
target_link_libraries(vitrine_jupace PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_jupace)

add_library(vitrine_nascom STATIC
  nascom/nascom.cpp
  nascom/nascom.h
  nascom/keyboard.cpp
  nascom/keyboard.h
  nascom/uart.cpp
  nascom/uart.h
  nascom/cassette.cpp
  nascom/cassette.h)
target_link_libraries(vitrine_nascom PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_nascom)

# All compiled-in cores, behind one registry.
add_library(vitrine_microbee STATIC
  microbee/disk.cpp
  microbee/disk.h
  microbee/keyboard.cpp
  microbee/keyboard.h
  microbee/microbee.cpp
  microbee/microbee.h
  microbee/microbee_tape.cpp
  microbee/microbee_tape.h)
target_link_libraries(vitrine_microbee PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_microbee)

add_library(vitrine_adam STATIC
  adam/adam.cpp
  adam/adam.h
  adam/disk.cpp
  adam/disk.h
  adam/firmware.cpp
  adam/firmware.h
  adam/keyboard.cpp
  adam/keyboard.h)
target_link_libraries(vitrine_adam PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_adamnet)
vitrine_target_defaults(vitrine_adam)

add_library(vitrine_tvc STATIC
  tvc/cassette.cpp
  tvc/cassette.h
  tvc/hbf.cpp
  tvc/hbf.h
  tvc/keyboard.cpp
  tvc/keyboard.h
  tvc/tvc.cpp
  tvc/tvc.h)
target_link_libraries(vitrine_tvc PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_tvc)

add_library(vitrine_attache STATIC
  attache/attache.cpp
  attache/attache.h
  attache/keyboard.cpp
  attache/keyboard.h)
target_link_libraries(vitrine_attache PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_attache)

add_library(vitrine_v1050 STATIC
  v1050/display.cpp
  v1050/display.h
  v1050/handshake.h
  v1050/keyboard.cpp
  v1050/keyboard.h
  v1050/v1050.cpp
  v1050/v1050.h)
target_link_libraries(vitrine_v1050 PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_v1050)

add_library(vitrine_rc702 STATIC
  rc702/keyboard.cpp
  rc702/keyboard.h
  rc702/rc702.cpp
  rc702/rc702.h)
target_link_libraries(vitrine_rc702 PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_rc702)

add_library(vitrine_idpartner STATIC
  idpartner/graphics_card.cpp
  idpartner/graphics_card.h
  idpartner/idpartner.cpp
  idpartner/idpartner.h
  idpartner/keyboard.cpp
  idpartner/keyboard.h)
target_link_libraries(vitrine_idpartner PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_idpartner)

add_library(vitrine_ampro STATIC
  ampro/ampro.cpp
  ampro/ampro.h)
target_link_libraries(vitrine_ampro PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_ampro)

add_library(vitrine_pcw16 STATIC
  pcw16/anne.cpp
  pcw16/anne.h
  pcw16/mouse.cpp
  pcw16/mouse.h
  pcw16/pcw16.cpp
  pcw16/pcw16.h)
target_link_libraries(vitrine_pcw16 PUBLIC vitrine::emu PRIVATE vitrine_ibmpc vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_pcw16)

add_library(vitrine_bondwell STATIC
  bondwell/bondwell.cpp
  bondwell/bondwell.h
  bondwell/bondwell14.cpp
  bondwell/bondwell14.h
  bondwell/bondwell2.cpp
  bondwell/bondwell2.h
  bondwell/keyboard14.cpp
  bondwell/keyboard14.h
  bondwell/keyboard2.cpp
  bondwell/keyboard2.h
  bondwell/roms.cpp
  bondwell/roms.h)
target_link_libraries(vitrine_bondwell PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_bondwell)

add_library(vitrine_zorba STATIC
  zorba/keyboard.cpp
  zorba/keyboard.h
  zorba/zorba.cpp
  zorba/zorba.h)
target_link_libraries(vitrine_zorba PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_zorba)

add_library(vitrine_xerox820 STATIC
  xerox820/keyboard.cpp
  xerox820/keyboard.h
  xerox820/models.h
  xerox820/xerox820.cpp
  xerox820/xerox820.h)
target_link_libraries(vitrine_xerox820 PUBLIC vitrine::emu PRIVATE vitrine_cpm vitrine_cores_shared)
vitrine_target_defaults(vitrine_xerox820)

add_library(vitrine_cores STATIC
  registry.cpp
  registry.h)
add_library(vitrine::cores ALIAS vitrine_cores)
add_library(vitrine_zx81 STATIC
  zx81/keyboard.cpp
  zx81/keyboard.h
  zx81/lambda8300.cpp
  zx81/lambda8300.h
  zx81/zx81.cpp
  zx81/zx81.h
  zx81/zx81_disk.cpp
  zx81/zx81_disk.h
  zx81/zx81_tape.h)
target_link_libraries(vitrine_zx81 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_zx81)
add_library(vitrine_aquarius STATIC
  aquarius/aquarius.cpp
  aquarius/aquarius.h
  aquarius/caq.cpp
  aquarius/caq.h
  aquarius/keyboard.cpp
  aquarius/keyboard.h)
target_link_libraries(vitrine_aquarius PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_aquarius)

add_library(vitrine_pet STATIC pet/pet.cpp pet/pet.h pet/media.cpp pet/media.h pet/keyboard.h pet/firmware.inc)
add_library(vitrine::pet ALIAS vitrine_pet)
target_link_libraries(vitrine_pet PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_pet)

add_library(vitrine_cbm2 STATIC
  cbm2/cbm2.cpp
  cbm2/cbm2.h
  cbm2/keyboard.h
  cbm2/machine.cpp
  cbm2/machine.h
  cbm2/media.cpp
  cbm2/media.h
  cbm2/osk.cpp
  cbm2/osk.h)
target_link_libraries(vitrine_cbm2 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_cbm2)

add_library(vitrine_radio86rk STATIC
  radio86rk/keyboard.cpp
  radio86rk/keyboard.h
  radio86rk/partner.cpp
  radio86rk/partner.h
  radio86rk/radio86rk.cpp
  radio86rk/radio86rk.h)
target_link_libraries(vitrine_radio86rk PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_radio86rk)

vitrine_add_moira(vitrine_moira_st vitrine::cores::atarist
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_atarist STATIC atarist/atarist.cpp atarist/atarist.h atarist/disks.cpp atarist/disks.h
  atarist/acsi.cpp atarist/acsi.h
  atarist/ikbd.cpp atarist/ikbd.h atarist/ikbd_protocol.cpp atarist/ikbd_protocol.h atarist/blitter.cpp atarist/blitter.h
  atarist/mega_ste.cpp atarist/mega_ste.h
  atarist/dma_sound.cpp atarist/dma_sound.h atarist/ports.cpp atarist/ports.h)
target_link_libraries(vitrine_atarist PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_moira_st)
vitrine_target_defaults(vitrine_atarist)
target_link_libraries(vitrine_cores PRIVATE vitrine_atarist)
target_link_libraries(vitrine_cores PRIVATE vitrine_sprinter)

# The TT030 and the Falcon030: cores of their own over the ST's parts, each with its own copy of the processor, a 68030.
vitrine_add_moira(vitrine_moira_atari030 vitrine::cores::atari030
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_atari030 STATIC
  atari030/atari030.cpp
  atari030/atari030.h
  atari030/clocks.h
  atari030/firmware.cpp
  atari030/firmware.h
  atari030/nvram.cpp
  atari030/nvram.h
  atari030/storage.cpp
  atari030/storage.h
  atari030/table_walk.h
  atari030/tt_scsi.cpp
  atari030/tt_scsi.h
  atari030/tt_video.cpp
  atari030/tt_video.h)
target_link_libraries(vitrine_atari030 PUBLIC vitrine::emu PRIVATE vitrine_atarist vitrine::devices
                                                                   vitrine_moira_atari030)
vitrine_target_defaults(vitrine_atari030)
target_link_libraries(vitrine_cores PRIVATE vitrine_atari030)

vitrine_add_moira(vitrine_moira_falcon030 vitrine::cores::falcon030
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_falcon030 STATIC
  falcon030/crossbar.cpp
  falcon030/crossbar.h
  falcon030/falcon030.cpp
  falcon030/falcon030.h
  falcon030/falcon_scsi.cpp
  falcon030/falcon_scsi.h
  falcon030/firmware.cpp
  falcon030/firmware.h
  falcon030/pads.cpp
  falcon030/pads.h
  falcon030/storage.cpp
  falcon030/storage.h
  falcon030/videl.cpp
  falcon030/videl.h)
target_link_libraries(vitrine_falcon030 PUBLIC vitrine::emu PRIVATE vitrine_atari030 vitrine_atarist vitrine::devices
                                                                    vitrine_moira_falcon030)
vitrine_target_defaults(vitrine_falcon030)
target_link_libraries(vitrine_cores PRIVATE vitrine_falcon030)

add_library(vitrine_pc98 STATIC
  pc98/board.cpp
  pc98/board.h
  pc98/clock.h
  pc98/disks.cpp
  pc98/disks.h
  pc98/firmware.cpp
  pc98/firmware.h
  pc98/graphics_memory.cpp
  pc98/graphics_memory.h
  pc98/hard_disk_image.cpp
  pc98/hard_disk_image.h
  pc98/ide.cpp
  pc98/ide.h
  pc98/keyboard.cpp
  pc98/keyboard.h
  pc98/model.h
  pc98/mouse.cpp
  pc98/mouse.h
  pc98/pc98.cpp
  pc98/pc98.h
  pc98/pegc.cpp
  pc98/pegc.h
  pc98/processors.cpp
  pc98/processors.h
  pc98/sasi.cpp
  pc98/sasi.h
  pc98/sound_boards.cpp
  pc98/sound_boards.h
  pc98/video.cpp
  pc98/video.h)
target_link_libraries(vitrine_pc98 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_pc98)
target_link_libraries(vitrine_cores PRIVATE vitrine_pc98)

add_library(vitrine_pc88va STATIC
  pc88va/board.cpp
  pc88va/board.h
  pc88va/clock.h
  pc88va/disks.cpp
  pc88va/disks.h
  pc88va/firmware.cpp
  pc88va/firmware.h
  pc88va/graphics_memory.cpp
  pc88va/graphics_memory.h
  pc88va/keyboard.cpp
  pc88va/keyboard.h
  pc88va/pc88va.cpp
  pc88va/pc88va.h
  pc88va/sgp.cpp
  pc88va/sgp.h
  pc88va/sound.cpp
  pc88va/sound.h
  pc88va/video.cpp
  pc88va/video.h)
target_link_libraries(vitrine_pc88va PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_pc80s31)
vitrine_target_defaults(vitrine_pc88va)
target_link_libraries(vitrine_cores PRIVATE vitrine_pc88va)

vitrine_add_moira(vitrine_moira_x68000 vitrine::cores::x68000
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_x68000 STATIC x68000/x68000.cpp x68000/x68000.h x68000/bus.h x68000/firmware.cpp x68000/firmware.h
  x68000/video.cpp x68000/video.h x68000/disks.cpp x68000/disks.h x68000/sasi.cpp x68000/sasi.h
  x68000/keyboard.cpp x68000/keyboard.h x68000/gamepads.cpp x68000/gamepads.h)
target_link_libraries(vitrine_x68000 PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_moira_x68000)
vitrine_target_defaults(vitrine_x68000)
target_link_libraries(vitrine_cores PRIVATE vitrine_x68000)

add_library(vitrine_fmtowns STATIC
  fmtowns/board.cpp
  fmtowns/board.h
  fmtowns/cd_drive.cpp
  fmtowns/cd_drive.h
  fmtowns/clock.h
  fmtowns/disks.cpp
  fmtowns/disks.h
  fmtowns/firmware.cpp
  fmtowns/firmware.h
  fmtowns/fmtowns.cpp
  fmtowns/fmtowns.h
  fmtowns/gamepads.cpp
  fmtowns/gamepads.h
  fmtowns/hard_disk_image.cpp
  fmtowns/hard_disk_image.h
  fmtowns/keyboard.cpp
  fmtowns/keyboard.h
  fmtowns/model.h
  fmtowns/processor.cpp
  fmtowns/processor.h
  fmtowns/scsi.cpp
  fmtowns/scsi.h
  fmtowns/sprites.cpp
  fmtowns/sprites.h
  fmtowns/video.cpp
  fmtowns/video.h)
target_link_libraries(vitrine_fmtowns PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_fmtowns)
target_link_libraries(vitrine_cores PRIVATE vitrine_fmtowns)

add_library(vitrine_ibmpc STATIC
  ibmpc/amstrad_system.cpp
  ibmpc/amstrad_video.cpp
  ibmpc/at_board.cpp
  ibmpc/at_board.h
  ibmpc/at_keys.cpp
  ibmpc/at_keys.h
  ibmpc/at_machine.cpp
  ibmpc/at_machine.h
  ibmpc/board.cpp
  ibmpc/board.h
  ibmpc/cassette.cpp
  ibmpc/cassette.h
  ibmpc/cga.cpp
  ibmpc/cga.h
  ibmpc/color_monitor.cpp
  ibmpc/color_monitor.h
  ibmpc/composite.cpp
  ibmpc/composite.h
  ibmpc/disks.cpp
  ibmpc/disks.h
  ibmpc/firmware.cpp
  ibmpc/firmware.h
  ibmpc/game_port.cpp
  ibmpc/game_port.h
  ibmpc/ibmpc.cpp
  ibmpc/ibmpc.h
  ibmpc/iga.cpp
  ibmpc/iga.h
  ibmpc/jr_keyboard_line.cpp
  ibmpc/jr_keyboard_line.h
  ibmpc/jr_video.cpp
  ibmpc/jr_video.h
  ibmpc/keyboard.cpp
  ibmpc/keyboard.h
  ibmpc/keyboard_layouts.cpp
  ibmpc/keyboard_layouts.h
  ibmpc/m24_system.cpp
  ibmpc/m24_system.h
  ibmpc/m24_video.cpp
  ibmpc/m24_video.h
  ibmpc/mda.cpp
  ibmpc/mda.h
  ibmpc/parallel_port.cpp
  ibmpc/parallel_port.h
  ibmpc/serial_mouse.cpp
  ibmpc/serial_mouse.h
  ibmpc/serial_port.cpp
  ibmpc/sound_cards.cpp
  ibmpc/serial_port.h
  ibmpc/tandy286_board.cpp
  ibmpc/tandy286_board.h
  ibmpc/time.h)
target_link_libraries(vitrine_ibmpc PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_ibmpc)
target_link_libraries(vitrine_cores PRIVATE vitrine_ibmpc)
target_link_libraries(vitrine_cores PRIVATE vitrine_m20)

vitrine_add_moira(vitrine_moira_ql vitrine::cores::ql
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_ql STATIC
  ql/ipc.cpp
  ql/ipc.h
  ql/keyboard.cpp
  ql/keyboard.h
  ql/media.cpp
  ql/media.h
  ql/ql.cpp
  ql/ql.h
  ql/trump_card.cpp
  ql/trump_card.h
  ql/zx8301.cpp
  ql/zx8301.h
  ql/zx8302.cpp
  ql/zx8302.h)
target_link_libraries(vitrine_ql PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_moira_ql)
vitrine_target_defaults(vitrine_ql)
target_link_libraries(vitrine_cores PRIVATE vitrine_ql)

vitrine_add_moira(vitrine_moira_mac vitrine::cores::mac
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
vitrine_add_moira(vitrine_moira_mac2 vitrine::cores::mac2
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
vitrine_add_moira(vitrine_moira_maclc vitrine::cores::maclc
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
vitrine_add_moira(vitrine_moira_macportable vitrine::cores::macportable
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
vitrine_add_moira(vitrine_moira_macquadra vitrine::cores::macquadra
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_mac_parts STATIC
  mac/colour_roms.cpp
  mac/colour_roms.h
  mac/keyboard.cpp
  mac/keyboard.h
  mac/storage.cpp
  mac/storage.h)
target_link_libraries(vitrine_mac_parts PUBLIC vitrine::emu vitrine::devices)
vitrine_target_defaults(vitrine_mac_parts)
# The machines with a 68020 or 68030, apart because each copy of the processor has its own definitions.
add_library(vitrine_mac_colour STATIC
  mac/board.h
  mac/colour_mac.cpp
  mac/colour_mac.h
  mac/display.cpp
  mac/display.h)
target_link_libraries(vitrine_mac_colour PUBLIC vitrine::emu PRIVATE vitrine_mac_parts vitrine_moira_mac2)
vitrine_target_defaults(vitrine_mac_colour)
add_library(vitrine_mac_lc STATIC
  mac/board.h
  mac/lc_mac.cpp
  mac/lc_mac.h)
target_link_libraries(vitrine_mac_lc PUBLIC vitrine::emu PRIVATE vitrine_mac_parts vitrine_moira_maclc)
vitrine_target_defaults(vitrine_mac_lc)
add_library(vitrine_mac_portable STATIC
  mac/board.h
  mac/portable_mac.cpp
  mac/portable_mac.h)
target_link_libraries(vitrine_mac_portable PUBLIC vitrine::emu PRIVATE vitrine_mac_parts vitrine_moira_macportable)
vitrine_target_defaults(vitrine_mac_portable)
add_library(vitrine_mac_quadra STATIC
  mac/board.h
  mac/quadra_mac.cpp
  mac/quadra_mac.h)
target_link_libraries(vitrine_mac_quadra PUBLIC vitrine::emu PRIVATE vitrine_mac_parts vitrine_moira_macquadra)
vitrine_target_defaults(vitrine_mac_quadra)
add_library(vitrine_mac STATIC
  mac/mac.cpp
  mac/mac.h
  mac/sound.cpp
  mac/sound.h)
target_link_libraries(vitrine_mac PUBLIC vitrine::emu PRIVATE vitrine_mac_parts vitrine_mac_colour vitrine_mac_lc
                      vitrine_mac_portable vitrine_mac_quadra
  vitrine_moira_mac)
vitrine_target_defaults(vitrine_mac)
target_link_libraries(vitrine_cores PRIVATE vitrine_mac)

vitrine_add_moira(vitrine_moira_lisa vitrine::cores::lisa
  MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_PRECISE_TIMING=true)
add_library(vitrine_lisa STATIC
  lisa/keyboard.cpp
  lisa/keyboard.h
  lisa/lisa.cpp
  lisa/lisa.h
  lisa/mmu.cpp
  lisa/mmu.h
  lisa/sound.cpp
  lisa/sound.h
  lisa/storage.cpp
  lisa/storage.h
  lisa/video.cpp
  lisa/video.h)
target_link_libraries(vitrine_lisa PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_moira_lisa)
vitrine_target_defaults(vitrine_lisa)
target_link_libraries(vitrine_cores PRIVATE vitrine_lisa)

add_library(vitrine_archimedes STATIC
  archimedes/floppy.cpp
  archimedes/floppy.h
  archimedes/keyboard.cpp
  archimedes/keyboard.h
  archimedes/archimedes.cpp
  archimedes/archimedes.h
  archimedes/cmos.cpp
  archimedes/cmos.h
  archimedes/firmware.inc
  archimedes/vidc.cpp
  archimedes/vidc.h
  archimedes/ioc.cpp
  archimedes/ioc.h
  archimedes/memc.cpp
  archimedes/memc.h)
target_link_libraries(vitrine_archimedes PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_archimedes)
target_link_libraries(vitrine_cores PRIVATE vitrine_archimedes)

add_library(vitrine_riscpc STATIC
  riscpc/board.cpp
  riscpc/board.h
  riscpc/iomd.cpp
  riscpc/iomd.h
  riscpc/keyboard.cpp
  riscpc/keyboard.h
  riscpc/riscpc.cpp
  riscpc/riscpc.h
  riscpc/storage.cpp
  riscpc/storage.h
  riscpc/super_io.cpp
  riscpc/super_io.h
  riscpc/time.h
  riscpc/vidc20.cpp
  riscpc/vidc20.h)
target_link_libraries(vitrine_riscpc PUBLIC vitrine::emu PRIVATE vitrine::devices vitrine_archimedes)
vitrine_target_defaults(vitrine_riscpc)
target_link_libraries(vitrine_cores PRIVATE vitrine_riscpc)

add_library(vitrine_acornsys STATIC
  acornsys/acornsys.cpp
  acornsys/acornsys.h
  acornsys/front_panel.cpp
  acornsys/front_panel.h
  acornsys/keyboard.cpp
  acornsys/keyboard.h
  acornsys/machine.cpp
  acornsys/machine.h)
target_link_libraries(vitrine_acornsys PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_acornsys)
target_link_libraries(vitrine_cores PRIVATE vitrine_acornsys)

add_library(vitrine_pc6001 STATIC pc6001/cassette.cpp pc6001/cassette.h pc6001/internal_disk.cpp
  pc6001/internal_disk.h pc6001/pc6001.cpp pc6001/pc6001.h pc6001/firmware.inc)
target_link_libraries(vitrine_pc6001 PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_pc6001)
target_link_libraries(vitrine_cores PRIVATE vitrine_pc6001)
add_library(vitrine_microtan STATIC
  microtan/firmware.cpp
  microtan/firmware.h
  microtan/keyboard.cpp
  microtan/keyboard.h
  microtan/microtan.cpp
  microtan/microtan.h)
target_link_libraries(vitrine_microtan PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_microtan)
target_link_libraries(vitrine_cores PRIVATE vitrine_microtan)

add_library(vitrine_osi STATIC
  osi/cassette.cpp
  osi/cassette.h
  osi/firmware.h
  osi/keyboard.cpp
  osi/keyboard.h
  osi/osi.cpp
  osi/osi.h
  osi/video.cpp
  osi/video.h)
target_link_libraries(vitrine_osi PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_osi)

add_library(vitrine_hector STATIC
  hector/hector.cpp
  hector/hector.h
  hector/keyboard.cpp
  hector/keyboard.h
  hector/video.cpp
  hector/video.h)
target_link_libraries(vitrine_hector PUBLIC vitrine::emu PRIVATE vitrine::devices)
vitrine_target_defaults(vitrine_hector)

target_link_libraries(vitrine_cores PUBLIC vitrine::emu PRIVATE vitrine_poly1 vitrine_cortex vitrine_triton vitrine_applix vitrine_pegasus vitrine_dai vitrine_testcore vitrine_zxspectrum vitrine_jukebox_core vitrine_samcoupe vitrine_amstradcpc vitrine_bbcmicro vitrine_c64 vitrine_mtx vitrine_msx vitrine_oric vitrine_atari800 vitrine_dragon vitrine_thomson vitrine_c16 vitrine_vic20 vitrine_electron vitrine_zx80 vitrine_zx81 vitrine_apple1 vitrine_apple2 vitrine_apple3 vitrine_apple2gs vitrine_pet vitrine_cbm2 vitrine_c128 vitrine_atom vitrine_einstein vitrine_osborne vitrine_kaypro vitrine_qx10 vitrine_m5 vitrine_enterprise vitrine_pcw vitrine_svi vitrine_sorcerer vitrine_trs80 vitrine_jupace vitrine_vtech vitrine_lynx vitrine_aquarius vitrine_cgenie vitrine_vg5000 vitrine_p2000t vitrine_galaksija vitrine_super80 vitrine_microbee vitrine_sc3000 vitrine_radio86rk vitrine_pv2000 vitrine_nascom vitrine_crvision vitrine_x1 vitrine_pc88 vitrine_fm7 vitrine_mz2500 vitrine_kc85 vitrine_amiga vitrine_osi vitrine_hector vitrine_primo vitrine_z1013 vitrine_z88 vitrine_m100 vitrine_tutor vitrine_kc87 vitrine_specialist vitrine_lviv vitrine_orion128 vitrine_bk vitrine_newbrain vitrine_vector06 vitrine_pmd85 vitrine_pasopia vitrine_dragonbeta)
add_library(vitrine_homelab STATIC
  homelab/common.cpp
  homelab/common.h
  homelab/homelab.cpp
  homelab/homelab.h
  homelab/homelab2.cpp
  homelab/homelab3.cpp
  homelab/keyboard.cpp
  homelab/keyboard.h)
target_link_libraries(vitrine_homelab PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_homelab)

add_library(vitrine_mpf2 STATIC
  mpf2/keyboard.cpp
  mpf2/keyboard.h
  mpf2/mpf2.cpp
  mpf2/mpf2.h
  mpf2/printer.h)
target_link_libraries(vitrine_mpf2 PUBLIC vitrine::emu PRIVATE vitrine_apple3 vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_mpf2)

add_library(vitrine_orao STATIC
  orao/keyboard.cpp
  orao/keyboard.h
  orao/orao.cpp
  orao/orao.h)
target_link_libraries(vitrine_orao PUBLIC vitrine::emu PRIVATE vitrine_cores_shared vitrine::devices)
vitrine_target_defaults(vitrine_orao)

target_link_libraries(vitrine_cores PRIVATE vitrine_homelab vitrine_mpf2 vitrine_orao vitrine_fm11 vitrine_dragonbeta)
target_link_libraries(vitrine_cores PUBLIC vitrine::emu PRIVATE vitrine_nc100 vitrine_px8 vitrine_px4 vitrine_x07 vitrine_poly1 vitrine_cortex vitrine_triton vitrine_applix vitrine_pegasus vitrine_dai vitrine_testcore vitrine_zxspectrum vitrine_jukebox_core vitrine_samcoupe vitrine_amstradcpc vitrine_bbcmicro vitrine_c64 vitrine_mtx vitrine_msx vitrine_oric vitrine_atari800 vitrine_dragon vitrine_thomson vitrine_c16 vitrine_vic20 vitrine_electron vitrine_zx80 vitrine_zx81 vitrine_apple1 vitrine_apple2 vitrine_apple3 vitrine_apple2gs vitrine_pet vitrine_cbm2 vitrine_c128 vitrine_atom vitrine_einstein vitrine_osborne vitrine_kaypro vitrine_qx10 vitrine_m5 vitrine_enterprise vitrine_pcw vitrine_svi vitrine_sorcerer vitrine_trs80 vitrine_jupace vitrine_vtech vitrine_lynx vitrine_aquarius vitrine_cgenie vitrine_vg5000 vitrine_p2000t vitrine_galaksija vitrine_super80 vitrine_microbee vitrine_sc3000 vitrine_radio86rk vitrine_pv2000 vitrine_nascom vitrine_crvision vitrine_x1 vitrine_pc88 vitrine_fm7 vitrine_mz2500 vitrine_kc85 vitrine_amiga vitrine_osi vitrine_hector vitrine_primo vitrine_z1013 vitrine_z88 vitrine_m100 vitrine_tutor vitrine_kc87 vitrine_specialist vitrine_lviv vitrine_orion128 vitrine_bk vitrine_newbrain vitrine_vector06 vitrine_pmd85 vitrine_pasopia vitrine_dragonbeta)
target_link_libraries(vitrine_cores PUBLIC vitrine::emu PRIVATE vitrine_c65 vitrine_mega65 vitrine_poly1 vitrine_cortex vitrine_triton vitrine_applix vitrine_pegasus vitrine_dai vitrine_testcore vitrine_zxspectrum vitrine_jukebox_core vitrine_samcoupe vitrine_amstradcpc vitrine_bbcmicro vitrine_c64 vitrine_mtx vitrine_msx vitrine_oric vitrine_atari800 vitrine_dragon vitrine_thomson vitrine_c16 vitrine_vic20 vitrine_electron vitrine_zx80 vitrine_zx81 vitrine_apple1 vitrine_apple2 vitrine_apple3 vitrine_apple2gs vitrine_pet vitrine_cbm2 vitrine_c128 vitrine_atom vitrine_einstein vitrine_osborne vitrine_kaypro vitrine_qx10 vitrine_m5 vitrine_enterprise vitrine_pcw vitrine_svi vitrine_sorcerer vitrine_trs80 vitrine_jupace vitrine_vtech vitrine_lynx vitrine_aquarius vitrine_cgenie vitrine_vg5000 vitrine_p2000t vitrine_galaksija vitrine_super80 vitrine_microbee vitrine_sc3000 vitrine_radio86rk vitrine_pv2000 vitrine_nascom vitrine_crvision vitrine_x1 vitrine_pc88 vitrine_fm7 vitrine_mz2500 vitrine_kc85 vitrine_amiga vitrine_osi vitrine_hector vitrine_primo vitrine_z1013 vitrine_z88 vitrine_m100 vitrine_tutor vitrine_kc87 vitrine_specialist vitrine_lviv vitrine_orion128 vitrine_bk vitrine_newbrain vitrine_vector06 vitrine_pmd85 vitrine_pasopia vitrine_dragonbeta)
target_link_libraries(vitrine_cores PRIVATE vitrine_phc25 vitrine_rx78 vitrine_smc777 vitrine_fp1100 vitrine_multi8 vitrine_vip vitrine_elf2 vitrine_telmac vitrine_comx35 vitrine_pecom vitrine_tmc600 vitrine_dragonbeta vitrine_jr100 vitrine_jr200 vitrine_basicmaster vitrine_bml3)
target_link_libraries(vitrine_cores PRIVATE vitrine_xerox820 vitrine_zorba vitrine_bondwell vitrine_attache vitrine_v1050 vitrine_rc702 vitrine_idpartner vitrine_ampro vitrine_pcw16)
target_link_libraries(vitrine_cores PRIVATE vitrine_iq151 vitrine_ondra vitrine_juku vitrine_a5105)
target_link_libraries(vitrine_cores PRIVATE vitrine_tiki100 vitrine_alphatronic vitrine_rm380z vitrine_rm480z)
target_link_libraries(vitrine_cores PRIVATE vitrine_husky vitrine_psion2)
target_link_libraries(vitrine_cores PRIVATE vitrine_trs80m2 vitrine_astrocade vitrine_apf vitrine_compucolor vitrine_videobrain vitrine_abc80 vitrine_abc800 vitrine_hx20 vitrine_segaai vitrine_spc1000 vitrine_mc1000 vitrine_bit90 vitrine_aquariusplus vitrine_poisk vitrine_mbc55x vitrine_rainbow vitrine_dream6800 vitrine_swtpc vitrine_altair680 vitrine_pyldin vitrine_laser500 vitrine_excalibur64)
target_link_libraries(vitrine_cores PRIVATE vitrine_specnext vitrine_tiki100 vitrine_alphatronic vitrine_rm380z vitrine_rm480z)
target_link_libraries(vitrine_cores PRIVATE vitrine_nabu)
target_link_libraries(vitrine_cores PRIVATE vitrine_pk8000)
target_link_libraries(vitrine_cores PRIVATE vitrine_hp85)

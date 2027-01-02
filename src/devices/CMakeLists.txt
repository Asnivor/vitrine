# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# Shared hardware, by function then component (cpu/z80, sound/ay3891x, storage/tape/...). Each
# component folder holds its sources, its tests (tests/, built into vitrine_tests) and a README
# naming where it came from.

add_library(vitrine_devices STATIC
  video/astrocade/astrocade_video.cpp
  video/astrocade/astrocade_video.h
  sound/astrocade_io/astrocade_sound.cpp
  sound/astrocade_io/astrocade_sound.h
  io/ins8154/ins8154.cpp
  io/ins8154/ins8154.h
  storage/tape/formats/apf_tape/apf_tape.cpp
  storage/tape/formats/apf_tape/apf_tape.h
  storage/tape/formats/bally_prg/bally_prg.cpp
  storage/tape/formats/bally_prg/bally_prg.h
  storage/floppy/formats/apf/apf_disk.cpp
  storage/floppy/formats/apf/apf_disk.h
  storage/floppy/formats/ccvf/ccvf.cpp
  storage/floppy/formats/ccvf/ccvf.h
  video/crt5027/crt5027.h
  cpu/ez80/ez80.h
  cpu/ez80/ez80_disassembler.cpp
  cpu/ez80/ez80_disassembler.h
  cpu/f8/f8.h
  cpu/f8/f8_disassembler.cpp
  cpu/f8/f8_disassembler.h
  io/f3853/f3853.h
  io/mk3870_timer/mk3870_timer.h
  video/uv201/uv201.h
  video/maria/maria.cpp
  video/maria/maria.h
  video/ppu2c02/ppu2c02.h
  video/sega315_5124/sega315_5124.cpp
  video/sega315_5124/sega315_5124.h
  games/mps7600/mps7600.cpp
  games/mps7600/mps7600.h
  games/mm57100/mm57100.cpp
  games/mm57100/mm57100.h
  cpu/arm/arm.cpp
  cpu/arm/arm32.cpp
  cpu/arm/arm32_disasm.cpp
  cpu/arm/arm7tdmi.cpp
  cpu/arm/arm7tdmi.h
  cpu/arm/arm7tdmi.inl
  cpu/sh2/sh2_cache.h
  cpu/sh2/sh2_units.cpp
  cpu/sh2/sh2_units.h
  cpu/sh2/sh7604.h
  cpu/sh2/sh7604.inl
  cpu/sh2/sh7604_recompiler.h
  cpu/sh2/sh7604_recompiler.inl
  cpu/sh2/sh_disassembler.cpp
  cpu/sh2/sh_disassembler.h
  cpu/sh2/sh_program.h
  cpu/sh1/sh7021.h
  cpu/sh1/sh7021.inl
  cpu/sh1/sh7021_units.cpp
  cpu/sh1/sh7021_units.h
  video/rh7500/rh7500.cpp
  video/rh7500/rh7500.h
  video/um6618/um6618.cpp
  video/um6618/um6618.h
  sound/upd937/upd937.cpp
  sound/upd937/upd937.h
  sound/um6619/um6619_sampler.cpp
  sound/um6619/um6619_sampler.h
  cpu/jrisc/jrisc.h
  cpu/jrisc/jrisc_disassembler.cpp
  cpu/jrisc/jrisc_disassembler.h
  cpu/arm/arm_disasm.cpp
  cpu/arm/thumb.h
  cpu/arm/thumb_disasm.cpp
  cpu/mcs48/mcs48_disasm.cpp
  storage/optical/cdic/cdic.cpp
  storage/optical/cr560b/cr560b.cpp
  storage/optical/cr560b/cr560b.h
  storage/optical/cdic/cdic.h
  storage/optical/lc8951/lc8951.cpp
  storage/optical/mitsumi_cd/mitsumi_cd.cpp
  storage/optical/mitsumi_cd/mitsumi_cd.h
  storage/memory_card/ds6417/ds6417.cpp
  storage/memory_card/ds6417/ds6417.h
  storage/memory_card/mega_cd/mega_cd_backup.cpp
  storage/memory_card/mega_cd/mega_cd_backup.h
  storage/memory_card/memory_base/memory_base.cpp
  storage/memory_card/memory_base/memory_base.h
  storage/memory_card/psx/psx_card.cpp
  storage/memory_card/psx/psx_card.h
  storage/memory_card/saturn/saturn_backup.cpp
  storage/memory_card/saturn/saturn_backup.h
  storage/memory_card/vmu/vmu_flash.cpp
  storage/memory_card/vmu/vmu_flash.h
  sound/dspp/dspp.cpp
  sound/dspp/dspp.h
  sound/sega315_5641/sega315_5641.cpp
  sound/sega315_5641/sega315_5641.h
  storage/optical/lc8951/lc8951.h
  storage/optical/cd_image/cd_bundle.cpp
  storage/optical/cd_image/cd_bundle.h
  sound/gf1/gravis_ultrasound.cpp
  sound/gf1/gravis_ultrasound.h
  sound/pssj/pssj_dac.cpp
  sound/pssj/pssj_dac.h
  sound/sound_blaster/sound_blaster.cpp
  storage/optical/atapi_drive/atapi_drive.cpp
  storage/optical/cd_image/cd_image.cpp
  storage/optical/cd_image/disc_file.cpp
  io/barcode/barcode.cpp
  io/barcode/barcode.h
  storage/optical/cd_image/disc_file.h
  storage/optical/laserdisc/disc_head.h
  storage/optical/laserdisc/laser_disc.cpp
  storage/optical/laserdisc/laser_disc.h
  storage/optical/laserdisc/laser_picture.cpp
  storage/optical/laserdisc/laser_picture.h
  storage/optical/laserdisc/laser_player.cpp
  storage/optical/laserdisc/laser_player.h
  storage/optical/laserdisc/qoi2.cpp
  storage/optical/laserdisc/qoi2.h
  nvram/nmc93c46/nmc93c46.cpp
  storage/hard_disk/disk_image.cpp
  storage/hard_disk/apple_blocks/block_disk.cpp
  storage/hard_disk/apple_blocks/block_disk.h
  storage/hard_disk/at_fixed_disk/at_fixed_disk.cpp
  storage/hard_disk/at_fixed_disk/at_fixed_disk.h
  storage/hard_disk/hd63463/hd63463.cpp
  storage/hard_disk/hd63463/hd63463.h
  storage/hard_disk/profile/profile_drive.cpp
  storage/hard_disk/profile/profile_drive.h
  storage/hard_disk/profile/profile_image.cpp
  storage/hard_disk/profile/profile_image.h
  storage/hard_disk/wd1002/wd1002.cpp
  storage/hard_disk/wd1002/wd1002.h
  storage/hard_disk/xt_fixed_disk/xt_fixed_disk.cpp
  storage/tape/formats/pc88_tape/pc88_tape.cpp
  storage/tape/formats/kc_cas/kc_cas_format.cpp
  sound/tc8802/tc8802.cpp
  sound/tc8802/tc8802.h
  sound/upd7752/upd7752.cpp
  storage/tape/formats/m100_co/m100_co_format.cpp
  storage/tape/formats/m100_co/m100_co_format.h
  storage/tape/formats/pc6001_tape/pc6001_tape.cpp
  storage/tape/formats/t77/t77.cpp
  io/upd1990a/upd1990a.cpp
  io/rp5c15/rp5c15.cpp
  io/rp5c15/rp5c15.h
  video/i82730/i82730.h
  video/upd3301/upd3301.cpp
  cpu/m6502/m6502.h
  cpu/m6502/m6510_port.h
  cpu/m6502/m6502_cmos.inl
  cpu/m6502/m6502_disassembler.cpp
  cpu/m6502/m6502_disassembler.h
  cpu/m6502/m6502_nmos.inl
  cpu/csg4510/csg4510.h
  cpu/csg4510/csg4510_disassembler.cpp
  cpu/csg4510/csg4510_disassembler.h
  cpu/m45gs02/m45gs02.h
  cpu/w65816/w65816.h
  cpu/w65816/w65816.inl
  cpu/w65816/w65816_disassembler.cpp
  cpu/w65816/w65816_disassembler.h
  cpu/r800/r800.h
  cpu/tms9900/tms9900.cpp
  cpu/tms9900/tms9900.h
  cpu/tms9900/execute.inl
  cpu/dsp56001/dsp56001.cpp
  cpu/dsp56001/dsp56001.h
  cpu/dsp56001/dsp56001_disassembler.cpp
  cpu/dsp56001/dsp56001_rom.cpp
  cpu/tms9900/tms9995.cpp
  cpu/tms9900/tms9995.h
  cpu/z80/z80.h
  cpu/z80/z80_disassembler.cpp
  cpu/z80/z80_disassembler.h
  io/cia6526/cia6526.cpp
  io/f018/f018.cpp
  io/f018/f018.h
  io/uart4510/uart4510.cpp
  io/uart4510/uart4510.h
  video/vic3/vic3.cpp
  video/vic3/vic3.h
  video/vic4/vic4.cpp
  video/vic4/vic4.h
  storage/floppy/controllers/f011/f011.cpp
  storage/floppy/controllers/f011/f011.h
  io/cia6526/cia6526.h
  io/mc6850/mc6850.cpp
  io/mc6850/mc6850.h
  sound/lmc1992/lmc1992.cpp
  sound/lmc1992/lmc1992.h
  sound/msm6258/msm6258.cpp
  sound/msm6258/msm6258.h
  io/hd63450/hd63450.cpp
  storage/scsi/controllers/mb89352/mb89352.cpp
  storage/scsi/controllers/mb89352/mb89352.h
  storage/harddisk/chd/chd_disk.cpp
  storage/harddisk/chd/chd_disk.h
  storage/harddisk/chd/chd_writer.cpp
  storage/harddisk/chd/chd_writer.h
  storage/harddisk/image/hard_disk_image.cpp
  storage/harddisk/image/hard_disk_image.h
  storage/harddisk/image/image_store.cpp
  storage/harddisk/image/image_store.h
  io/e0516/e0516.cpp
  io/e0516/e0516.h
  io/msm58321/msm58321.cpp
  io/msm58321/msm58321.h
  io/i8279/i8279.cpp
  io/i8279/i8279.h
  io/mc68681/mc68681.cpp
  io/mc68681/mc68681.h
  io/upd71071/upd71071.cpp
  io/upd71071/upd71071.h
  sound/xa_adpcm/xa_adpcm.cpp
  sound/xa_adpcm/xa_adpcm.h
  sound/rf5c68/rf5c68.cpp
  sound/rf5c68/rf5c68.h
  storage/scsi/cdrom/scsi_cdrom.cpp
  storage/scsi/cdrom/scsi_cdrom.h
  storage/scsi/chain/scsi_chain.cpp
  storage/scsi/chain/scsi_chain.h
  storage/scsi/controllers/mesh/mesh.cpp
  storage/scsi/controllers/mesh/mesh.h
  storage/scsi/controllers/ncr53c96/ncr53c96.cpp
  storage/scsi/controllers/ncr53c96/ncr53c96.h
  storage/scsi/controllers/wd33c93/wd33c93.cpp
  storage/scsi/controllers/wd33c93/wd33c93.h
  storage/scsi/disk/scsi_disk.cpp
  storage/scsi/disk/scsi_disk.h
  io/hd63450/hd63450.h
  io/z8530/z8530.cpp
  io/z8530/z8530.h
  io/mc68901/mc68901.cpp
  io/mc68901/mc68901.h
  io/mos6525/tpi6525.cpp
  io/mos6525/tpi6525.h
  io/mc6846/mc6846.cpp
  io/mc6846/mc6846.h
  io/mc6821/mc6821.cpp
  io/mc6821/mc6821.h
  io/kr2376/kr2376.cpp
  io/kr2376/kr2376.h
  video/sff96364/sff96364.cpp
  video/sff96364/sff96364.h
  io/tms9902/tms9902.cpp
  io/tms9902/tms9902.h
  io/tms9911/tms9911.cpp
  io/tms9911/tms9911.h
  io/mc6840/mc6840.cpp
  io/mc6840/mc6840.h
  io/mc6844/mc6844.cpp
  io/mc6844/mc6844.h
  io/mc6854/mc6854.cpp
  io/mc6854/mc6854.h
  io/tms5501/tms5501.h
  io/i8253/i8253.cpp
  io/i8253/i8253.h
  io/ppi8255/ppi8255.h
  io/z8536/z8536.h
  io/upd7002/upd7002.h
  io/adc0844/adc0844.h
  io/adb/adb_device.cpp
  io/adb/adb_device.h
  io/adb/adb_transceiver.cpp
  io/adb/adb_transceiver.h
  io/i80130/i80130.cpp
  io/i80130/i80130.h
  io/i8256/i8256.cpp
  io/i8256/i8256.h
  io/i80186_peripherals/i80186_peripherals.cpp
  io/i80186_peripherals/i80186_peripherals.h
  io/egret/egret.cpp
  io/egret/egret.h
  io/mac_pmu/mac_pmu.cpp
  io/mac_pmu/mac_pmu.h
  io/pseudovia/pseudovia.cpp
  io/pseudovia/pseudovia.h
  io/via6522/via6522.cpp
  io/via6522/via6522.h
  logic/pal16l8/pal16l8.h
  io/tube/tube_ula.cpp
  io/tube/tube_ula.h
  sound/dac/dac8.h
  sound/pcd3311/pcd3311.h
  nvram/am29f040/am29f040.cpp
  nvram/am29f040/am29f040.h
  nvram/at29c010/at29c010.cpp
  nvram/at29c010/at29c010.h
  nvram/i28f008sa/i28f008sa.cpp
  nvram/i28f008sa/i28f008sa.h
  nvram/x24c01/x24c01.cpp
  nvram/x24c01/x24c01.h
  sound/rp2a03/rp2a03.cpp
  sound/rp2a03/rp2a03.h
  sound/rp2c33/rp2c33.cpp
  sound/rp2c33/rp2c33.h
  sound/vrc6/vrc6.h
  sound/n163/n163.h
  nvram/i2c_eeprom/i2c_eeprom.cpp
  nvram/i2c_eeprom/i2c_eeprom.h
  nvram/pcd8572/pcd8572.cpp
  nvram/pcd8572/pcd8572.h
  printer/cbm_serial_printer/cbm_serial_printer.cpp
  printer/cbm_serial_printer/cbm_serial_printer.h
  printer/epson_m160/epson_m160.cpp
  printer/epson_m160/epson_m160.h
  printer/game_boy_printer/game_boy_printer.cpp
  printer/game_boy_printer/game_boy_printer.h
  printer/serial_printer/serial_printer.cpp
  printer/serial_printer/serial_printer.h
  printer/zx_printer/zx_printer.cpp
  printer/zx_printer/zx_printer.h
  io/tms9901/tms9901.cpp
  io/tms9901/tms9901.h
  rtc/mk48t08/mk48t08.cpp
  rtc/mk48t08/mk48t08.h
  soc/scc68070/cycles.cpp
  soc/scc68070/scc68070.cpp
  soc/scc68070/scc68070.h
  rtc/mm58274/mm58274.cpp
  rtc/mm58274/mm58274.h
  rtc/mm58174/mm58174.cpp
  rtc/mm58174/mm58174.h
  rtc/mm58167/mm58167.cpp
  rtc/start_time.h
  rtc/mm58167/mm58167.h
  rtc/msm6242/msm6242.cpp
  rtc/msm6242/msm6242.h
  rtc/msm5832/msm5832.cpp
  rtc/msm5832/msm5832.h
  rtc/mc146818/mc146818.cpp
  rtc/mc146818/mc146818.h
  rtc/ds17887/ds17887.cpp
  rtc/ds17887/ds17887.h
  storage/archive/lha/lha.cpp
  storage/archive/lha/lha.h
  sound/music/ay/ay_file.cpp
  sound/music/ay/ay_file.h
  sound/music/sid/sid_file.cpp
  sound/music/sid/sid_file.h
  sound/music/tracker/etracker.cpp
  sound/music/tracker/etracker.h
  sound/music/tracker/pt3.cpp
  sound/music/tracker/pt3.h
  sound/music/tracker/tracker.cpp
  sound/music/tracker/tracker.h
  sound/music/vgm/vgm.cpp
  sound/music/vgm/vgm.h
  storage/cartridge/atari_car/atari_car.cpp
  storage/cartridge/atari_car/atari_car.h
  storage/cartridge/bs_memory/bs_memory.cpp
  storage/cartridge/bs_memory/bs_memory.h
  storage/cartridge/cbm_crt/cbm_crt.cpp
  storage/cartridge/cbm_crt/cbm_crt.h
  storage/cartridge/cpc/cpc_cartridge.cpp
  storage/cartridge/cpc/cpc_cartridge.h
  storage/cartridge/ibm_pcjr/jr_cartridge.cpp
  storage/cartridge/ibm_pcjr/jr_cartridge.h
  storage/cartridge/loopy/loopy_cartridge.cpp
  storage/cartridge/loopy/loopy_cartridge.h
  storage/cartridge/mangajuku/mangajuku_cartridge.cpp
  storage/cartridge/mangajuku/mangajuku_cartridge.h
  storage/cartridge/game_boy_advance/gba_cartridge.cpp
  storage/cartridge/game_boy_advance/gba_cartridge.h
  storage/cartridge/n64/n64_header.cpp
  storage/cartridge/n64/n64_header.h
  storage/cartridge/super_acan/super_acan_cartridge.cpp
  storage/cartridge/super_acan/super_acan_cartridge.h
  storage/cartridge/exelmemoire/exelmemoire_image.cpp
  storage/cartridge/exelmemoire/exelmemoire_image.h
  storage/cartridge/psion_datapack/psion_datapack.cpp
  storage/cartridge/psion_datapack/psion_datapack.h
  storage/cartridge/psion_datapack/psion_programs.cpp
  storage/cartridge/psion_datapack/psion_programs.h
  storage/cartridge/ti99_rpk/rpk.cpp
  storage/cartridge/ti99_rpk/rpk.h
  storage/cartridge/timex_dck/dck.cpp
  storage/cartridge/x16_crt/x16_cartridge.cpp
  storage/cartridge/x16_crt/x16_cartridge.h
  storage/sd_card/fat32_card.cpp
  storage/sd_card/fat32_card.h
  storage/sd_card/fat32_files.cpp
  storage/sd_card/fat32_files.h
  storage/sd_card/fat_volume.cpp
  storage/sd_card/fat_volume.h
  storage/sd_card/sd_card.cpp
  storage/sd_card/sd_card.h
  rtc/mcp7940n/mcp7940n.cpp
  rtc/mcp7940n/mcp7940n.h
  storage/cartridge/timex_dck/dck.h
  storage/program/amsdos/amsdos.cpp
  storage/program/amsdos/amsdos.h
  storage/program/apple1/apple1_program.cpp
  storage/program/apple1/apple1_program.h
  storage/program/atari_dos/atari_program.cpp
  storage/program/atari_dos/atari_program.h
  storage/program/atom_atm/atm.h
  storage/program/headersave/headersave.cpp
  storage/program/headersave/headersave.h
  storage/program/intel_hex/intel_hex.cpp
  storage/program/intel_hex/intel_hex.h
  storage/program/mtx_run/mtx_run.h
  storage/program/ordos/ordos.cpp
  storage/program/ordos/ordos.h
  storage/program/solos_ent/solos_ent.cpp
  storage/program/solos_ent/solos_ent.h
  storage/program/sprinter_exe/sprinter_exe.cpp
  storage/program/sprinter_exe/sprinter_exe.h
  storage/program/super80_ql/super80_ql.cpp
  storage/program/super80_ql/super80_ql.h
  storage/program/trs80_cmd/trs80_cmd.cpp
  storage/program/trs80_cmd/trs80_cmd.h
  storage/program/vz/vz.cpp
  storage/program/vz/vz.h
  storage/snapshot/ace/ace_snapshot.cpp
  storage/snapshot/ace/ace_snapshot.h
  storage/snapshot/nex/nex.cpp
  storage/snapshot/nex/nex.h
  storage/snapshot/spg/spg.cpp
  storage/snapshot/spg/spg.h
  storage/snapshot/cpc/cpc_snapshot.cpp
  storage/snapshot/cpc/cpc_snapshot.h
  storage/snapshot/galaksija/galaksija_snapshot.cpp
  storage/snapshot/galaksija/galaksija_snapshot.h
  storage/snapshot/microtan/microtan_snapshot.cpp
  storage/snapshot/microtan/microtan_snapshot.h
  storage/snapshot/nascom/nas.cpp
  storage/snapshot/nascom/nas.h
  storage/snapshot/primo/primo_program.cpp
  storage/snapshot/primo/primo_program.h
  storage/snapshot/sorcerer/sorcerer_snapshot.cpp
  storage/snapshot/sorcerer/sorcerer_snapshot.h
  storage/snapshot/z80_registers.h
  storage/snapshot/zx_spectrum/rzx.cpp
  storage/snapshot/zx_spectrum/rzx.h
  storage/snapshot/zx_spectrum/zx_snapshot.cpp
  storage/snapshot/zx_spectrum/zx_snapshot.h
  storage/quickdisk/quickdisk.cpp
  storage/quickdisk/quickdisk.h
  storage/microdrive/microdrive.cpp
  storage/microdrive/microdrive.h
  storage/ata/ata_device.cpp
  storage/ata/ata_device.h
  storage/ide/atapi_cd.cpp
  storage/ide/atapi_cd.h
  storage/ide/ide_channel.cpp
  storage/ide/ide_channel.h
  storage/scsi/apple_cd/apple_cd.cpp
  storage/scsi/apple_cd/apple_cd.h
  storage/scsi/nec_cd/nec_cd.cpp
  storage/scsi/nec_cd/nec_cd.h
  storage/scsi/bus_target/scsi_bus_target.cpp
  storage/scsi/bus_target/scsi_bus_target.h
  storage/scsi/bus_disk/scsi_bus_disk.cpp
  storage/scsi/bus_disk/scsi_bus_disk.h
  storage/scsi/xebec_s1410/xebec_s1410.cpp
  storage/scsi/xebec_s1410/xebec_s1410.h
  storage/scsi/ncr5380/ncr5380.cpp
  storage/scsi/ncr5380/ncr5380.h
  storage/floppy/media/hard_sector_disk.cpp
  storage/floppy/media/hard_sector_disk.h
  storage/floppy/media/sony_disk.cpp
  storage/floppy/media/sony_disk.h
  storage/floppy/media/twiggy_disk.cpp
  storage/floppy/media/twiggy_disk.h
  storage/floppy/formats/twiggy/twiggy_image.cpp
  storage/floppy/formats/twiggy/twiggy_image.h
  storage/floppy/drives/twiggy/twiggy.cpp
  storage/floppy/drives/twiggy/twiggy.h
  storage/floppy/formats/mac/mac_disk.cpp
  storage/floppy/formats/mac/mac_disk.h
  storage/floppy/drives/sony35/sony35.cpp
  storage/floppy/drives/sony35/sony35.h
  storage/floppy/controllers/h17/h17.cpp
  storage/floppy/controllers/h17/h17.h
  storage/floppy/controllers/imsai_fif/imsai_fif.cpp
  storage/floppy/controllers/imsai_fif/imsai_fif.h
  storage/floppy/controllers/iwm/iwm.cpp
  storage/floppy/controllers/iwm/iwm.h
  cpu/avr8/avr8.cpp
  cpu/avr8/avr8.h
  cpu/avr8/avr8.inl
  cpu/avr8/avr8_disassembler.cpp
  cpu/avr8/avr8_disassembler.h
  cpu/gigatron/gigatron.h
  cpu/lh5801/lh5801.h
  cpu/lh5801/lh5801_disassembler.cpp
  cpu/lh5801/lh5801_disassembler.h
  io/lh5810/lh5810.h
  storage/floppy/controllers/mits_dcdd/mits_dcdd.cpp
  storage/floppy/controllers/northstar_mdsad/mdsad.cpp
  storage/floppy/controllers/northstar_mdsad/mdsad.h
  storage/floppy/controllers/poly_mini/poly_mini.cpp
  storage/floppy/controllers/poly_mini/poly_mini.h
  storage/floppy/controllers/mits_dcdd/mits_dcdd.h
  storage/floppy/controllers/lisa_fdc/lisa_fdc.cpp
  storage/floppy/controllers/lisa_fdc/lisa_fdc.h
  storage/floppy/controllers/swim/swim.cpp
  storage/floppy/controllers/swim/swim.h
  storage/floppy/formats/a2r/a2r.cpp
  storage/floppy/formats/a2r/a2r.h
  rtc/macrtc/macrtc.cpp
  rtc/macrtc/macrtc.h
  sound/ay3891x/ay3891x.cpp
  sound/ay3891x/ay3891x.h
  bus/apple2/mockingboard/mockingboard.cpp
  bus/apple2/mockingboard/mockingboard.h
  bus/apple2/mouse_card/mouse_card.cpp
  bus/apple2/mouse_card/mouse_card.h
  bus/apple2/block_card/block_card.cpp
  bus/apple2/block_card/block_card.h
  bus/apple2/block_card/firmware.h
  bus/apple2/clock_card/clock_card.h
  bus/apple2/clock_card/firmware.h
  bus/apple2/softcard/softcard.h
  bus/apple2/parallel_card/parallel_card.h
  bus/apple2/videoterm/videoterm.cpp
  bus/apple2/videoterm/videoterm.h
  bus/nubus/nubus.cpp
  bus/nubus/nubus.h
  cpu/m6805/m6805.h
  cpu/m68705p3/m68705p3.h
  cpu/m6805/m6805_disassembler.cpp
  cpu/m6805/m6805_disassembler.h
  cpu/m6805/m6805_processor.h
  cpu/m6805/mc6805r2.h
  cpu/m68hc05/m68hc05.h
  sound/dfac/dfac.h
  sound/asc/asc.cpp
  sound/easc/easc.cpp
  sound/easc/easc.h
  sound/asc/asc.h
  sound/dave/dave.cpp
  sound/dave/dave.h
  sound/saa1099/saa1099.cpp
  sound/saa1099/saa1099.h
  sound/reverb/freeverb.cpp
  sound/reverb/freeverb.h
  sound/msm5205/msm5205.cpp
  sound/msm5205/msm5205.h
  sound/msm6295/msm6295.cpp
  sound/msm6295/msm6295.h
  nvram/mbm29dl400/mbm29dl400.cpp
  nvram/mbm29dl400/mbm29dl400.h
  rtc/s3511/s3511.cpp
  rtc/s3511/s3511.h
  soc/aswan/aswan.h
  soc/aswan/aswan_eeprom.cpp
  soc/aswan/aswan_eeprom.h
  soc/aswan/aswan_sound.cpp
  soc/aswan/aswan_sound.h
  soc/aswan/aswan_video.cpp
  soc/aswan/aswan_video.h
  soc/h8_328/h8_328.h
  soc/lc8670/lc8670.h
  soc/sm8521/sm8521.h
  soc/sm8521/sm8521_sound.cpp
  soc/sm8521/sm8521_sound.h
  soc/tmp95c061/tmp95c061.cpp
  soc/tmp95c061/tmp95c061.h
  nvram/ngp_flash/ngp_flash.cpp
  nvram/ngp_flash/ngp_flash.h
  sound/t6w28/t6w28.cpp
  sound/t6w28/t6w28.h
  video/k1ge/k1ge.cpp
  video/k1ge/k1ge.h
  sound/vboy_vsu/vboy_vsu.cpp
  sound/vboy_vsu/vboy_vsu.h
  sound/qsound/qsound.cpp
  sound/qsound/qsound.h
  sound/sn76489/sn76489.cpp
  io/z80dma/z80dma.cpp
  io/z80dma/z80dma.h
  io/z80ctc/z80ctc.cpp
  io/z80ctc/z80ctc.h
  io/z80pio/z80pio.cpp
  io/z80pio/z80pio.h
  io/tms9914/tms9914.cpp
  io/tms9914/tms9914.h
  io/z80dart/z80dart.cpp
  io/z80dart/z80dart.h
  io/z80sio/z80sio.cpp
  io/z80sio/z80sio.h
  video/tms9918/tms9918.cpp
  video/tms9918/tms9918.h
  video/ef9345/ef9345.cpp
  video/ef9345/ef9345.h
  video/tea1002/tea1002.cpp
  video/tea1002/tea1002.h
  video/v9938/v9938.cpp
  video/vector_screen/vector_screen.cpp
  video/vector_screen/vector_screen.h
  video/vera/vera.cpp
  video/vera/vera.h
  video/vera/vera_draw.cpp
  video/vera/vera_fx.cpp
  video/vera/vera_sound.cpp
  video/vera/vera_sound.h
  video/v9938/v9938.h
  rtc/rp5c01/rp5c01.cpp
  rtc/rp5c01/rp5c01.h
  video/dafb/dafb.cpp
  video/dafb/dafb.h
  video/mdc824/mdc824.cpp
  video/mdc824/mdc824.h
  video/ariel/ariel.cpp
  video/ariel/ariel.h
  video/toby/toby.cpp
  video/toby/toby.h
  video/nick/nick.cpp
  video/nick/nick.h
  sound/sn76489/sn76489.h
  sound/scc/scc.cpp
  sound/scc/scc.h
  storage/tape/formats/msx_cas/msx_cas_format.cpp
  storage/tape/formats/svi_cas/svi_cas_format.cpp
  storage/tape/formats/h8t/h8t.cpp
  storage/tape/formats/h8t/h8t.h
  storage/tape/formats/cuts_tape/cuts_tape.cpp
  storage/tape/formats/cuts_tape/cuts_tape.h
  storage/tape/formats/phc_tape/phc_tape.cpp
  storage/tape/formats/phc_tape/phc_tape.h
  storage/tape/formats/dai_tape/dai_tape.cpp
  storage/tape/formats/dai_tape/dai_tape.h
  storage/tape/formats/sorcerer_tape/sorcerer_tape.cpp
  storage/tape/formats/sorcerer_tape/sorcerer_tape.h
  sound/pokey/pokey.cpp
  sound/pokey/pokey.h
  video/antic/antic.cpp
  video/antic/antic.h
  video/gtia/gtia.cpp
  video/gtia/gtia.h
  sound/sp0256/sp0256.cpp
  sound/sp0256/sp0256.h
  sound/sp0256/sp0256_clocked.h
  sound/htmusic/htmusic.cpp
  sound/htmusic/htmusic.h
  sound/tms5110/tms5110.cpp
  sound/tms5110/tms5110.h
  sound/tms5220/speech_tables.h
  sound/tms5220/tms5220.cpp
  sound/tms5220/tms5220.h
  sound/tms5220/tms5220_clocked.h
  sound/tms6100/tms6100.h
  sound/ym7128/ym7128.cpp
  sound/ym7128/ym7128.h
  sound/ymz263/ymz263.cpp
  sound/ymz263/ymz263.h
  sound/sc01a/sc01a.cpp
  sound/sc01a/sc01a.h
  video/mm5445/mm5445.h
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
  storage/floppy/controllers/tms9909/tms9909.cpp
  storage/floppy/controllers/tms9909/tms9909.h
  storage/floppy/controllers/wd1772/wd1772.cpp
  storage/floppy/controllers/wd1772/wd1772.h
  storage/floppy/controllers/wd1772/wd1793_states.h
  storage/floppy/drives/floppy_drive.cpp
  storage/floppy/drives/floppy_drive.h
  storage/floppy/formats/atarist/st.cpp
  storage/floppy/formats/atarist/st.h
  storage/floppy/formats/atarist/stx.cpp
  storage/floppy/formats/atarist/stx.h
  storage/floppy/formats/acorn/archimedes_formats.cpp
  storage/floppy/formats/acorn/archimedes_formats.h
  storage/floppy/formats/acorn/acorn_formats.cpp
  storage/floppy/formats/acorn/acorn_formats.h
  storage/floppy/formats/pc98/pc98_formats.cpp
  storage/floppy/formats/pc98/pc98_formats.h
  storage/floppy/formats/x68000/x68000_formats.cpp
  storage/floppy/formats/x68000/x68000_formats.h
  storage/floppy/formats/cgd/cgd.cpp
  storage/floppy/formats/cgd/cgd.h
  storage/floppy/formats/dti/dti.cpp
  storage/floppy/formats/dti/dti.h
  storage/floppy/formats/larken/larken.cpp
  storage/floppy/formats/larken/larken.h
  storage/floppy/formats/vtech/vtech_disk.cpp
  storage/floppy/formats/vtech/vtech_disk.h
  storage/floppy/formats/d88/d88.cpp
  storage/floppy/formats/d88/d88.h
  storage/floppy/formats/fm11/fm11_raw.cpp
  storage/floppy/formats/fm11/fm11_raw.h
  storage/floppy/formats/cpm/cpm_disks.cpp
  storage/floppy/formats/exeldos/exeldos.cpp
  storage/floppy/formats/fd5_dos/fd5_dos.cpp
  storage/floppy/formats/nas_dos/nas_dos.cpp
  storage/floppy/formats/cpm/cpm_disks.h
  storage/floppy/formats/disk_formats.h
  storage/floppy/formats/dsk/dsk_format.cpp
  storage/floppy/formats/ct_raw/ct_raw_format.cpp
  storage/floppy/formats/flux/flux_tools.cpp
  storage/floppy/formats/flux/flux_tools.h
  storage/floppy/formats/hfe/hfe_format.cpp
  storage/floppy/formats/pc/fat12_disk.cpp
  storage/floppy/formats/pc/fat12_disk.h
  storage/floppy/formats/pc/pc_formats.cpp
  storage/floppy/formats/hxc_stream/hxc_stream_format.cpp
  storage/floppy/formats/ipf/ipf_format.cpp
  storage/floppy/formats/kryoflux/kryoflux_format.cpp
  storage/floppy/formats/mfi/mfi_format.cpp
  storage/floppy/formats/scp/scp_format.cpp
  storage/floppy/formats/sector_formats.cpp
  storage/floppy/formats/written_disk.cpp
  storage/floppy/formats/sam/sam_formats.cpp
  storage/floppy/formats/oric/oric_formats.cpp
  storage/floppy/formats/oric/oric_formats.h
  storage/floppy/formats/m20/m20_disks.cpp
  storage/floppy/formats/m20/m20_disks.h
  storage/floppy/formats/sorcerer/sorcerer_formats.cpp
  storage/floppy/formats/sorcerer/sorcerer_formats.h
  storage/floppy/formats/thomson/sap.cpp
  storage/floppy/formats/thomson/sap.h
  storage/floppy/formats/trs80/trs80_formats.cpp
  storage/floppy/formats/trs80/trs80_formats.h
  storage/floppy/formats/sam/sam_formats.h
  storage/floppy/formats/d81/d81.cpp
  storage/floppy/formats/d81/d81.h
  storage/floppy/formats/nib/nib.cpp
  storage/floppy/formats/nib/nib.h
  storage/floppy/formats/p64/p64.cpp
  storage/floppy/formats/p64/p64.h
  storage/floppy/formats/atari8/disk_image.cpp
  storage/floppy/formats/atari8/disk_image.h
  storage/floppy/formats/h8d/h8d.cpp
  storage/floppy/formats/h8d/h8d.h
  storage/floppy/formats/luxor/abc_disk.cpp
  storage/floppy/formats/luxor/abc_disk.h
  storage/floppy/formats/luxor/abc_dos.cpp
  storage/floppy/formats/luxor/abc_dos.h
  storage/floppy/formats/apridisk/apridisk.cpp
  storage/floppy/formats/apridisk/apridisk.h
  storage/floppy/formats/imd/imd.cpp
  storage/floppy/formats/victor9000/victor_disk.cpp
  storage/floppy/formats/victor9000/victor_flux.cpp
  storage/floppy/formats/victor9000/victor_disk.h
  storage/floppy/formats/imd/imd.h
  storage/floppy/formats/imsai_dsk/imsai_dsk.cpp
  storage/floppy/formats/imsai_dsk/imsai_dsk.h
  storage/floppy/formats/mits_dsk/mits_dsk.cpp
  storage/floppy/formats/mits_dsk/mits_dsk.h
  storage/floppy/formats/anadisk/anadisk.cpp
  storage/floppy/formats/anadisk/anadisk.h
  storage/floppy/formats/copyqm/copyqm.cpp
  storage/floppy/formats/copyqm/copyqm.h
  storage/floppy/formats/td0/td0_format.cpp
  storage/floppy/media/flux_disk.cpp
  storage/floppy/media/flux_disk.h
  storage/floppy/media/amiga_format.cpp
  storage/floppy/media/amiga_format.h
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
  storage/tape/formats/oric_tap/oric_tap.cpp
  storage/tape/formats/oric_tap/oric_tap.h
  storage/tape/formats/c64tap/c64tap_format.cpp
  storage/floppy/media/gcr_disk.cpp
  storage/floppy/media/gcr_disk.h
  storage/drives/luxor_55_21046/luxor_55_21046.cpp
  storage/drives/luxor_55_21046/luxor_55_21046.h
  storage/drives/cbm1541/cbm1541.cpp
  storage/drives/cbm1541/cbm1541.h
  storage/drives/cbm1541/gcr_head.cpp
  storage/drives/cbm1541/gcr_head.h
  storage/drives/cbm1551/cbm1551.cpp
  storage/drives/cbm1551/cbm1551.h
  storage/drives/cbm1571/cbm1571.cpp
  storage/drives/cbm1571/cbm1571.h
  storage/drives/cbm1581/cbm1581.cpp
  storage/drives/cbm1581/cbm1581.h
  storage/drives/cbm_dual/cbm_dual.cpp
  storage/drives/cbm_dual/cbm_dual.h
  storage/floppy/formats/d80/d80.cpp
  storage/floppy/formats/d80/d80.h
  io/mos6702/mos6702.h
  storage/drives/hx5102/hx5102.cpp
  storage/drives/hx5102/hx5102.h
  bus/hexbus/hexbus.h
  bus/hexbus/oso.cpp
  bus/hexbus/oso.h
  bus/hexbus/tp0370.cpp
  bus/hexbus/tp0370.h
  storage/tape/analysis/fsk_reader.cpp
  storage/tape/analysis/fsk_reader.h
  storage/tape/analysis/tape_protection.cpp
  storage/tape/analysis/tape_protection.h
  storage/tape/formats/c64tap/cbm_tape.cpp
  storage/tape/formats/c64tap/cbm_tape.h
  storage/tape/formats/wav/wav_format.cpp
  storage/tape/formats/wavpack/wavpack_format.cpp
  storage/tape/formats/wavpack/wavpack_format.h
  storage/tape/tape_block.cpp
  storage/tape/tape_block.h
  video/dots/dots.h
  video/crt_monitor/crt_monitor.cpp
  video/crt_monitor/crt_monitor.h
  video/multisync_monitor/multisync_monitor.cpp
  video/multisync_monitor/multisync_monitor.h
  video/ega_vga/ega_vga.cpp
  video/ega_vga/ega_vga.h
  video/crtc6845/crtc6845.h
  video/crtc6845/crtc6845.inl
  video/saa5050/saa5050.cpp
  video/saa5050/saa5050.h
  video/saa5050/saa5050_font.inl
  video/tv_decoder/four.h
  video/tv_decoder/rgb_television.cpp
  video/tv_decoder/rgb_television.h
  video/tv_decoder/tv_decoder.cpp
  video/tv_decoder/tv_decoder.h
  video/vic2/vic2.cpp
  video/vic2/vic2.h
  video/vic2/vic2_palette.cpp
  video/vic2/vic2_palette.h
  video/ted7360/ted7360.h
  video/ted7360/ted7360.inl
  video/ted7360/ted7360_palette.cpp
  video/ted7360/ted7360_palette.h)
add_library(vitrine::devices ALIAS vitrine_devices)
find_package(miniz CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
target_link_libraries(vitrine_devices PUBLIC vitrine::emu PRIVATE miniz::miniz)
find_package(WavPack CONFIG REQUIRED)
target_link_libraries(vitrine_devices PRIVATE WavPack::WavPack chdr lhasa nlohmann_json::nlohmann_json)
vitrine_target_defaults(vitrine_devices)

# The MCS-48 microcontrollers (the PCW's keyboard controller).
target_sources(vitrine_devices PRIVATE
  cpu/mcs48/mcs48.h
  cpu/mcs51/mcs51.h)

# General Instrument's PIC1650 and PIC1655 (electronic games), and their disassembler.
target_sources(vitrine_devices PRIVATE
  cpu/pic165x/pic165x.h
  cpu/pic165x/pic165x_disassembler.cpp
  cpu/pic165x/pic165x_disassembler.h)

# National's MM57109, a calculator chip for computers (the ELF II's Math board), and its MM5799 (Mattel's Basketball,
# Soccer and Hockey) with a disassembler.
target_sources(vitrine_devices PRIVATE
  cpu/mm57109/decimal.cpp
  cpu/mm57109/decimal.h
  cpu/mm57109/mm57109.cpp
  cpu/mm57109/mm57109.h
  cpu/mm5799/mm5799.h
  cpu/mm5799/mm5799_disassembler.cpp
  cpu/mm5799/mm5799_disassembler.h)

# Matsushita's MN1400 (Lakeside's Computer Perfection, Tomy's Basketball), and its disassembler.
target_sources(vitrine_devices PRIVATE
  cpu/mn1400/mn1400.h
  cpu/mn1400/mn1400_disassembler.cpp
  cpu/mn1400/mn1400_disassembler.h)

# AMI's S2152 (Parker Brothers' Wildfire), and its disassembler.
target_sources(vitrine_devices PRIVATE
  cpu/amis2000/amis2000.h
  cpu/amis2000/amis2000_disassembler.cpp
  cpu/amis2000/amis2000_disassembler.h)

# Fujitsu's MB8841 (Scrabble Lexor), and its disassembler.
target_sources(vitrine_devices PRIVATE
  cpu/mb88xx/mb88xx.h
  cpu/mb88xx/mb88xx_disassembler.cpp
  cpu/mb88xx/mb88xx_disassembler.h)

# Suwa Seikosha's SMC1112 (the K-2-8's display).
target_sources(vitrine_devices PRIVATE
  cpu/smc1102/smc1102.h)

# Mitsubishi's M58846 (Coleco's Frogger, Gakken's Jungler), and its disassembler.
target_sources(vitrine_devices PRIVATE
  cpu/melps4/melps4.h
  cpu/melps4/melps4_disassembler.cpp
  cpu/melps4/melps4_disassembler.h)

# National's COP400 family (the Lisa's keyboard, mouse and clock, the NewBrain's keyboard, tape and display, handheld
# games) and its disassembler.
target_sources(vitrine_devices PRIVATE
  cpu/cop400/cop400.h
  cpu/cop400/cop400_disassembler.cpp
  cpu/cop400/cop400_disassembler.h)

# The Motorola MC6801 family (the MC-10's MC6803, with its timer, ports and serial port).
target_sources(vitrine_devices PRIVATE
  cpu/m6801/m6801.h
  cpu/m6801/m6801_disassembler.cpp
  cpu/m6801/m6801_disassembler.h)

# The Dragon's and the Tandy Color Computer's chips: the 6809, the SAM, the VDG and the full 6821 PIA.
target_sources(vitrine_devices PRIVATE
  cpu/m6809/m6809.h
  cpu/m6809/m6809_disassembler.cpp
  cpu/m6809/m6809_disassembler.h
  io/mc6821/pia6821.cpp
  io/mc6821/pia6821.h
  io/mos6551/mos6551.h
  logic/mc6883/mc6883.cpp
  logic/mc6883/mc6883.h
  storage/floppy/formats/cortex_dsk/cortex_dsk.cpp
  storage/floppy/formats/cortex_dsk/cortex_dsk.h
  storage/floppy/formats/flex_dsk/flex_dsk.cpp
  storage/floppy/formats/flex_dsk/flex_dsk.h
  storage/floppy/formats/jvc_vdk/jvc_vdk.cpp
  storage/floppy/formats/jvc_vdk/jvc_vdk.h
  storage/floppy/formats/nabu/nabu_disk.cpp
  storage/floppy/formats/nabu/nabu_disk.h
  storage/tape/formats/cas/cas_format.cpp
  video/mc6847/mc6847.h
  video/mc6847/mc6847_font.inl
  video/ef9340/ef9340.cpp
  video/ef9340/ef9340.h
  video/ay38900/ay38900.cpp
  video/ay38900/ay38900.h
  video/ay38800/ay38800.cpp
  video/ay38800/ay38800.h
  video/i8244/i8244.cpp
  video/i8244/i8244.h
  video/i8244/i8244_characters.inl
  video/hlcd0488/hlcd0488.h
  video/screen_artwork/mame_layout.cpp
  video/screen_artwork/mame_layout.h
  video/screen_artwork/screen_artwork.cpp
  video/screen_artwork/screen_artwork.h
  video/lcd_glass/lcd_glass.cpp
  video/lcd_glass/lcd_glass.h
  video/lcd_glass/svg.cpp
  video/lcd_glass/svg.h
  video/s2636/s2636.cpp
  video/s2636/s2636.h
  video/s2637/font.h
  video/s2637/s2637.cpp
  video/s2637/s2637.h
  video/tia/audio.h
  video/tia/sprites.h
  video/tia/tia.cpp
  video/tia/tia.h
  video/gime/gime.cpp
  video/gime/gime.h
  video/gime/gime_font.inl)

# The Apple II's Disk II controller and its disk image formats (DOS/ProDOS order, NIB, WOZ).
target_sources(vitrine_devices PRIVATE
  storage/floppy/controllers/agat840/agat840.cpp
  storage/floppy/controllers/agat840/agat840.h
  storage/floppy/controllers/disk2/disk2.cpp
  storage/floppy/controllers/disk2/disk2.h
  storage/floppy/formats/agat/agat_disk.cpp
  storage/floppy/formats/agat/agat_disk.h
  storage/floppy/formats/apple/apple_disk.cpp
  storage/floppy/formats/apple/apple_disk.h
  storage/floppy/formats/apple/sony_gcr.cpp
  storage/floppy/formats/apple/sony_gcr.h
  storage/floppy/formats/apple/two_img.cpp
  storage/floppy/formats/apple/two_img.h)

# The uPD7801, of the Casio FP-1100 and the Super Cassette Vision, and the latter's sound chip.
target_sources(vitrine_devices PRIVATE
  cpu/upd7801/upd7801.h
  cpu/upd7801/upd7801.inl
  cpu/upd7801/upd7801_disassembler.cpp
  cpu/upd7801/upd7801_disassembler.h
  cpu/upd7810/upd7810.h
  cpu/upd7810/upd7810.inl
  cpu/upd7810/upd7810_disassembler.cpp
  cpu/upd7810/upd7810_disassembler.h
  sound/upd1771/upd1771.cpp
  sound/upd1771/upd1771.h)

# The Atari Lynx's chips and cards.
target_sources(vitrine_devices PRIVATE
  soc/atari_lynx/cartridge.cpp
  soc/atari_lynx/cartridge.h
  soc/atari_lynx/mikey.cpp
  soc/atari_lynx/mikey.h
  soc/atari_lynx/mikey_uart.cpp
  soc/atari_lynx/suzy.cpp
  soc/atari_lynx/suzy.h
  soc/atari_lynx/suzy_ticks.h
  soc/atari_lynx/suzy_timing.cpp)

# The Game Boy's chip and cartridges.
target_sources(vitrine_devices PRIVATE
  soc/game_boy/bus.cpp
  soc/game_boy/cartridge.cpp
  soc/game_boy/cartridge.h
  soc/game_boy/cpu.cpp
  soc/game_boy/game_boy_chip.h
  soc/game_boy/mega_duck.h
  soc/game_boy/oam_fault.cpp
  soc/game_boy/old_game_palettes.h
  soc/game_boy/power.cpp
  soc/game_boy/registers.h
  soc/game_boy/sm83_disassembler.cpp
  soc/game_boy/sm83_disassembler.h
  soc/game_boy/sound.cpp
  soc/game_boy/timing.cpp
  soc/game_boy/video.cpp)

# The Apple IIGS's own chips: its sound chip, the keyboard's microcontroller, the clock, the serial ports, and the IWM
# with Apple's drives.
target_sources(vitrine_devices PRIVATE
  cpu/m740/m50740.h
  cpu/m740/m50740.inl
  cpu/m740/m740.h
  cpu/m740/m740.inl
  io/adb_gs/adb_gs_device.cpp
  io/adb_gs/adb_gs_device.h
  io/apple_rtc/apple_rtc.cpp
  io/apple_rtc/apple_rtc.h
  sound/es5503/es5503.cpp
  sound/es5503/es5503.h
  storage/floppy/drives/apple/apple_drives.cpp
  storage/floppy/drives/apple/apple_drives.h
  storage/floppy/drives/apple/cell_head.cpp
  storage/floppy/drives/apple/cell_head.h)

# What the recompilers share. Without sljit (another host processor) no code is made, and the interpreters do it all.
target_sources(vitrine_devices PRIVATE
  cpu/recompiler/code_memory.cpp
  cpu/recompiler/code_memory.h
  cpu/recompiler/code_pages.h
  cpu/recompiler/emitter.cpp
  cpu/recompiler/emitter.h
  cpu/recompiler/register_cache.h)
if(TARGET sljit)
  target_link_libraries(vitrine_devices PRIVATE sljit)
  target_compile_definitions(vitrine_devices PRIVATE VITRINE_HAS_SLJIT=1)
endif()

# The Bandai Pippin's: the PowerPC 603, and Apple's chips round it.
target_sources(vitrine_devices PRIVATE
  cpu/ppc603/ppc603.h
  cpu/ppc603/ppc603.inl
  cpu/ppc603/ppc603_recompiler.h
  cpu/ppc603/ppc603_recompiler.inl
  cpu/ppc603/ppc_decode.cpp
  cpu/ppc603/ppc_decode.h
  cpu/ppc603/ppc_disassembler.cpp
  cpu/ppc603/ppc_disassembler.h
  cpu/ppc603/ppc_float.cpp
  cpu/ppc603/ppc_float.h
  video/n64_rdp/combiner.h
  video/n64_rdp/depth.h
  video/n64_rdp/spans.h
  video/n64_rdp/texture.h
  video/n64_rdp/processor.h
  video/n64_rdp/software.h
  cpu/rsp/rsp.h
  cpu/rsp/rsp_recompiler.h
  cpu/rsp/rsp_recompiler.inl
  cpu/rsp/scalar.inl
  cpu/rsp/transfers.inl
  cpu/rsp/vector.inl
  cpu/vr4300/vr4300.h
  cpu/vr4300/vr4300.inl
  cpu/vr4300/vr4300_float.cpp
  cpu/vr4300/vr4300_float.h
  cpu/vr4300/vr4300_recompiler.h
  cpu/vr4300/vr4300_recompiler.inl
  io/cuda/cuda.cpp
  io/cuda/cuda.h
  io/dbdma/dbdma.h
  io/grand_central/grand_central.h
  io/i2c_registers/i2c_registers.cpp
  io/i2c_registers/i2c_registers.h
  sound/awacs/awacs.h
  video/taos/taos.cpp
  video/taos/taos.h)

# The VIC-20's chip: the 6560/6561 VIC (its picture, sound, light pen and pots).
target_sources(vitrine_devices PRIVATE
  terminal/h19/h19.cpp
  terminal/h19/h19.h
  video/vdm1/vdm1.cpp
  video/vdm1/vdm1.h
  video/vic6560/vic6560.cpp
  video/vic6560/vic6560.h
  video/vic6560/vic6560_palette.cpp
  video/vic6560/vic6560_palette.h)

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
  sound/sid/residfp/Integrator6581.h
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

# The Samsung SPC-1000's tapes.
target_sources(vitrine_devices PRIVATE
  storage/tape/formats/spc1000_tape/spc1000_tape.cpp
  storage/tape/formats/spc1000_tape/spc1000_tape.h)

# The CCE MC-1000's tapes.
target_sources(vitrine_devices PRIVATE
  storage/tape/formats/mc1000_tape/mc1000_tape.cpp
  storage/tape/formats/pc_tape/pc_tape.cpp
  storage/tape/formats/pc_tape/pc_tape.h
  storage/tape/formats/mc1000_tape/mc1000_tape.h)

# The VTech Laser 350/500/700's tapes and disks.
target_sources(vitrine_devices PRIVATE
  storage/tape/formats/laser500_tape/laser500_tape.cpp
  storage/tape/formats/laser500_tape/laser500_tape.h
  storage/floppy/formats/laser_nic/laser_nic.cpp
  storage/floppy/formats/laser_nic/laser_nic.h)

# The Radio-86RK family's RK cassette tape format.
target_sources(vitrine_devices PRIVATE
  storage/tape/formats/rk_cas/rk_cas_format.cpp)

# The Vector-06C's cassette recordings.
target_sources(vitrine_devices PRIVATE
  storage/tape/formats/vector_tape/vector_tape.cpp
  storage/tape/formats/vector_tape/vector_tape.h)

# The Ondra's.
target_sources(vitrine_devices PRIVATE
  storage/tape/formats/ondra_tap/ondra_tap.cpp
  storage/tape/formats/ondra_tap/ondra_tap.h)

# The IQ 151's: texts.
target_sources(vitrine_devices PRIVATE
  storage/tape/formats/a5105_tape/a5105_tape.cpp
  storage/tape/formats/apple2_tape/apple2_tape.cpp
  storage/tape/formats/apple2_tape/apple2_tape.h
  storage/tape/formats/a5105_tape/a5105_tape.h
  storage/tape/formats/iq151_tape/iq151_tape.cpp
  storage/tape/formats/iq151_tape/iq151_tape.h)

# The PMD 85's and the MATO's.
target_sources(vitrine_devices PRIVATE
  storage/tape/formats/pmd85_tape/pmd85_tape.cpp
  storage/tape/formats/pmd85_tape/pmd85_tape.h)

# The Micronique Hector's cassette format (.k7/.cin/.for) and the TI SN76477 sound generator.
target_sources(vitrine_devices PRIVATE
  storage/tape/formats/hector_tape/hector_tape.cpp
  storage/tape/formats/nascom_cas/nascom_cas.cpp
  storage/tape/formats/nascom_cas/nascom_cas.h
  storage/tape/formats/x07_tape/x07_tape.cpp
  storage/tape/formats/x07_tape/x07_tape.h
  storage/tape/formats/x1_tape/x1_tape.cpp
  storage/tape/formats/x1_tape/x1_tape.h
  storage/tape/formats/hector_tape/hector_tape.h
  sound/sn76477/sn76477.cpp
  sound/sn76477/sn76477.h)

# The Intel 8275 CRT controller and 8257 DMA controller (the Radio-86RK family).
target_sources(vitrine_devices PRIVATE
  video/hd44102/hd44102.cpp
  video/hd44102/hd44102.h
  video/gamate_video/gamate_video.cpp
  video/gamate_video/gamate_video.h
  io/nsc810/nsc810.cpp
  io/nsc810/nsc810.h
  video/hd44780/hd44780.cpp
  video/hd44780/hd44780.h
  video/svision_lcd/svision_lcd.cpp
  video/svision_lcd/svision_lcd.h
  sound/svision_sound/svision_sound.cpp
  sound/svision_sound/svision_sound.h
  video/hd61830/hd61830.cpp
  video/hd61830/hd61830.h
  video/msm6255/msm6255.cpp
  video/msm6255/msm6255.h
  sound/upd7759/upd7759.cpp
  sound/upd7759/upd7759.h
  storage/tape/recording/tape_recording.cpp
  storage/tape/recording/tape_recording.h
  cpu/superfx/superfx.cpp
  cpu/superfx/superfx.h
  cpu/hg51b/hg51b.cpp
  cpu/hg51b/hg51b.h
  cpu/upd7725/upd7725.cpp
  cpu/upd777/upd777.cpp
  cpu/upd777/upd777.h
  cpu/upd777/upd777_disassembler.cpp
  cpu/upd777/upd777_disassembler.h
  cpu/upd7725/upd7725.h
  cpu/h8300/h8300.h
  cpu/h8300/h8300_disassembler.cpp
  cpu/h8300/h8300_disassembler.h
  cpu/lc86k/lc86k.h
  cpu/lc86k/lc86k_disassembler.cpp
  cpu/lc86k/lc86k_disassembler.h
  cpu/sm8500/sm8500.h
  cpu/sm8500/sm8500_disassembler.cpp
  cpu/sm8500/sm8500_disassembler.h
  cpu/tlcs900h/tlcs900h.h
  cpu/tlcs900h/tlcs900h_disassembler.cpp
  cpu/tlcs900h/tlcs900h_disassembler.h
  cpu/v30mz/v30mz.h
  cpu/v810/v810.h
  cpu/v810/v810_disassembler.cpp
  cpu/v810/v810_disassembler.h
  cpu/v810/v810_float.cpp
  cpu/v810/v810_float.h
  cpu/spc700/spc700.cpp
  cpu/spc700/spc700.h
  cpu/spc700/spc700_disassembler.cpp
  sound/s_dsp/gaussian_table.h
  sound/s_dsp/s_dsp.cpp
  sound/s_dsp/s_dsp.h
  soc/snes_sound/snes_sound.cpp
  soc/snes_sound/snes_sound.h
  soc/s_cpu/s_cpu.h
  logic/sdd1/sdd1.cpp
  logic/sdd1/sdd1.h
  logic/spc7110/spc7110.cpp
  logic/spc7110/spc7110.h
  rtc/rtc4513/rtc4513.cpp
  rtc/rtc4513/rtc4513.h
  soc/sa1/sa1.cpp
  soc/sa1/sa1.h
  soc/s_cpu/s_cpu.inl
  video/mcd212/mcd212.cpp
  video/mcd212/mcd212.h
  video/snes_ppu/layers.cpp
  video/snes_ppu/rows.cpp
  video/snes_ppu/snes_beam.h
  video/snes_ppu/snes_ppu.cpp
  video/snes_ppu/snes_ppu.h
  video/vboy_vip/vboy_vip.cpp
  video/vboy_vip/vboy_vip.h
  video/cps1/cps1_video.cpp
  video/cps1/cps1_video.h
  video/snk_lspc/snk_lspc.cpp
  video/snk_lspc/snk_lspc.h
  video/sed1520/sed1520.cpp
  video/sed1520/sed1520.h
  video/upd7227/upd7227.cpp
  video/upd7227/upd7227.h
  video/ef9367/ef9367.cpp
  video/ef9367/ef9367.h
  video/scn2674/scn2674.cpp
  video/scn2674/scn2674.h
  video/i8275/i8275.cpp
  video/i8275/i8275.h
  io/i8257/i8257.cpp
  io/i8257/i8257.h)

# The Intel 8080 (the Radio-86RK family) and its disassembler.
target_sources(vitrine_devices PRIVATE
  cpu/i8080/i8080.h
  cpu/i8080/i8080_disassembler.cpp
  cpu/i8080/i8080_disassembler.h
  cpu/i8080/i8085.h)

# The RCA CDP1802, its video chips and what else its machines have.
target_sources(vitrine_devices PRIVATE
  cpu/cdp1802/cdp1802.h
  cpu/cdp1802/cdp1802_disassembler.cpp
  cpu/cdp1802/cdp1802_disassembler.h
  io/cdp1871/cdp1871.h
  sound/cdp1863/cdp1863.h
  storage/floppy/formats/comx/comx_disk.cpp
  storage/floppy/formats/comx/comx_disk.h
  storage/program/comx/comx_program.cpp
  storage/program/comx/comx_program.h
  storage/program/cosmac/cosmac_program.cpp
  storage/program/cosmac/cosmac_program.h
  video/cdp1861/cdp1861.h
  video/cdp1861/cdp1862.h
  video/cdp1869/cdp1869.h
  video/cdp1869/cdp1869_sound.h)

# The Grundy NewBrain's cassette files.
target_sources(vitrine_devices PRIVATE
  storage/tape/formats/newbrain_tape/newbrain_tape.cpp
  storage/tape/formats/newbrain_tape/newbrain_tape.h)

# The National JR-200's I/O chip.
target_sources(vitrine_devices PRIVATE
  io/mn1271/mn1271.cpp
  io/mn1271/mn1271.h)

# The BraiLab's speech chip, and the cassette files of the HomeLab and the Orao.
target_sources(vitrine_devices PRIVATE
  sound/mea8000/mea8000.cpp
  sound/mea8000/mea8000.h
  storage/tape/formats/homelab_htp/homelab_htp.cpp
  storage/tape/formats/homelab_htp/homelab_htp.h
  storage/tape/formats/ct2_tape/ct2_tape.cpp
  storage/tape/formats/ct2_tape/ct2_tape.h
  storage/tape/formats/orao_tap/orao_tap.cpp
  storage/tape/formats/orao_tap/orao_tap.h)

# The cassette files of the National JR-100 and JR-200, the Hitachi Basic Master Jr and the Basic Master Level 3.
target_sources(vitrine_devices PRIVATE
  storage/tape/formats/bmjr_tape/bmjr_tape.cpp
  storage/tape/formats/bmjr_tape/bmjr_tape.h
  storage/tape/formats/cjr/cjr.cpp
  storage/tape/formats/cjr/cjr.h
  storage/tape/formats/fsk_writer.h
  storage/tape/formats/ep128_tape/ep128_tape.cpp
  storage/tape/formats/ep128_tape/ep128_tape.h
  storage/tape/formats/jr100_prg/jr100_prg.cpp
  storage/tape/formats/jr100_prg/jr100_prg.h
  storage/tape/formats/l3_tape/l3_tape.cpp
  storage/tape/formats/l3_tape/l3_tape.h
  storage/tape/formats/s1_tape/s1_tape.cpp
  storage/tape/formats/s1_tape/s1_tape.h)

# The 1801VM1, the PDP-11 on a chip of the Elektronika BK, and the PDP-11 disassembler.
target_sources(vitrine_devices PRIVATE
  cpu/k1801vm1/k1801vm1.h
  cpu/k1801vm1/k1801vm1_timer.cpp
  cpu/k1801vm1/k1801vm1_timer.h
  cpu/k1801vm1/pdp11_disassembler.cpp
  cpu/k1801vm1/pdp11_disassembler.h)

# Zilog's Z8001 (the Olivetti M20) and its disassembler.
target_sources(vitrine_devices PRIVATE
  cpu/z8000/z8000_disassembler.cpp
  cpu/z8000/z8000_disassembler.h
  cpu/z8000/z8000_registers.cpp
  cpu/z8000/z8000_registers.h
  cpu/z8000/z8001.h
  cpu/z8000/z8001.inl)

# The 15IE terminal's processor, a board of TTL chips.
target_sources(vitrine_devices PRIVATE
  cpu/ie15/ie15.h)

# The 1801VM2, the UKNC's two processors.
target_sources(vitrine_devices PRIVATE
  cpu/k1801vm2/k1801vm2.h)

# The rest of the Elektronika BK: its keyboard, video and floppy controllers and its cassette and .bin files.
target_sources(vitrine_devices PRIVATE
  io/k1801vp014/k1801vp014.cpp
  io/k1801vp014/k1801vp014.h
  storage/floppy/controllers/k1801vp128/k1801vp128.cpp
  storage/floppy/controllers/k1801vp128/k1801vp128.h
  storage/floppy/controllers/kmd/kmd.cpp
  storage/floppy/controllers/kmd/kmd.h
  storage/floppy/controllers/rx01/rx01.cpp
  storage/floppy/controllers/rx01/rx01.h
  storage/tape/formats/bk_tape/bk_tape.cpp
  storage/tape/formats/bk_tape/bk_tape.h
  video/k1801vp037/k1801vp037.cpp
  video/k1801vp037/k1801vp037.h)

# The x86 family (docs/x86.md): what all of them share, then each processor.
target_sources(vitrine_devices PRIVATE
  cpu/x86/x86_common.h
  cpu/x86/x86_disassembler.cpp
  cpu/x86/x86_disassembler.h
  cpu/x86/x86_trace.h
  cpu/x86/core/x86_core.h
  cpu/x86/core/x86_core_alu.inl
  cpu/x86/core/x86_core_execute.inl
  cpu/x86/core/x86_core_memory.inl
  cpu/x86/core/x86_core_system.inl
  cpu/x86/core/x86_core_timing.inl
  cpu/x87/float80.cpp
  cpu/x87/float80.h
  cpu/x87/float80_functions.cpp
  cpu/x87/float80_internal.h
  cpu/x87/uint128.h
  cpu/x87/x87.cpp
  cpu/x87/x87.h
  cpu/i80186/i80186.h
  cpu/i80286/i80286.h
  cpu/i80386/i80386.h
  cpu/i8086/i8086.h
  cpu/i8086/i8086_bus.inl
  cpu/i8086/i8086_execute.inl
  cpu/i8089/i8089.h
  io/mc6852/mc6852.cpp
  io/mc6852/mc6852.h
  sound/hc55516/hc55516.cpp
  sound/hc55516/hc55516.h
  cpu/v30/v30.h
  cpu/v30/v30_8080.inl
  cpu/v30/v30_bus.inl
  cpu/v30/v30_execute.inl
  cpu/v30/v30_extended.inl
  io/amx_cpc_mouse/amx_cpc_mouse.cpp
  io/amx_cpc_mouse/amx_cpc_mouse.h
  io/i8042/at_keyboard.cpp
  io/i8042/at_keyboard.h
  io/i8042/i8042.cpp
  io/i8042/i8042.h
  io/i8042/scan_codes.h
  io/msx_mouse/msx_mouse.cpp
  io/msx_mouse/msx_mouse.h
  io/ps2_mouse/ps2_mouse.cpp
  io/ps2_mouse/ps2_mouse.h
  io/i8237/i8237.h
  io/i8259/i8259.cpp
  io/i8259/i8259.h
  io/cuts/cuts_interface.cpp
  io/cuts/cuts_interface.h
  io/im6402/im6402.cpp
  io/im6402/im6402.h
  io/lk201/lk201.cpp
  io/lk201/lk201.h
  io/ez80f92/ez80f92.cpp
  io/ez80f92/ez80f92.h
  io/ins8250/ins8250.cpp
  io/ins8250/ins8250.h
  io/scn2661/scn2661.cpp
  io/scn2661/scn2661.h)

# The NEC PC-98's own chips.
target_sources(vitrine_devices PRIVATE
  terminal/ascii_terminal/ascii_terminal.cpp
  terminal/ascii_terminal/ascii_terminal.h
  io/i8155/i8155.cpp
  io/i8155/i8155.h
  io/i8251/i8251.cpp
  io/i8251/i8251.h
  io/mpu401/mpu401.cpp
  io/mpu401/mpu401.h
  io/upd4990a/upd4990a.cpp
  io/upd4990a/upd4990a.h
  io/ym3802/ym3802.cpp
  io/ym3802/ym3802.h
  video/upd7220/upd7220.h
  video/upd7220/upd7220_impl.h)

target_sources(vitrine_devices PRIVATE
  sound/huc6280_psg/huc6280_psg.h
  sound/huc6280_psg/huc6280_psg.cpp
  video/huc6260/huc6260.cpp
  video/huc6260/huc6260.h
  video/huc6270/huc6270.cpp
  video/huc6270/huc6270.h)

# The PC-FX's chips, and its drive.
target_sources(vitrine_devices PRIVATE
  sound/huc6230/huc6230.cpp
  sound/huc6230/huc6230.h
  storage/scsi/nec_cd_fx/nec_cd_fx.cpp
  storage/scsi/nec_cd_fx/nec_cd_fx.h
  video/huc6261/huc6261.cpp
  video/huc6261/huc6261.h
  video/huc6271/huc6271.cpp
  video/huc6271/huc6271.h
  video/huc6272/huc6272.cpp
  video/huc6272/huc6272.h
  soc/saturn_scu/scu.h
  soc/saturn_scu/scu.inl
  soc/saturn_scu/scu_dsp.cpp
  soc/saturn_scu/scu_dsp.h
  soc/saturn_scu/scu_dsp.inl
  sound/scsp/scsp.cpp
  sound/scsp/scsp.h
  sound/scsp/scsp_dsp.cpp
  sound/scsp/scsp_dsp.h
  sound/scsp/scsp_dsp_code.cpp
  sound/scsp/scsp_dsp_code.h
  storage/optical/saturn_cd/saturn_cd.cpp
  storage/optical/saturn_cd/saturn_cd.h
  video/saturn_vdp1/steppers.h
  video/saturn_vdp1/vdp1.cpp
  video/saturn_vdp1/vdp1.h
  video/saturn_vdp2/vdp2.cpp
  video/saturn_vdp2/vdp2.h
  video/saturn_vdp2/vdp2_draw.cpp
  video/saturn_vdp2/vdp2_picture.h)

# Hudson's PC Engine processor and disassembler.
target_sources(vitrine_devices PRIVATE
  cpu/huc6280/huc6280.h
  cpu/huc6280/huc6280.inl
  cpu/huc6280/huc6280.cpp)

# The PlayStation's R3000A with its geometry engine, its graphics processor and its sound processor.
target_sources(vitrine_devices PRIVATE
  cpu/r3000/r3000.h
  cpu/r3000/r3000.inl
  cpu/r3000/r3000.cpp
  cpu/r3000/r3000_recompiler.h
  cpu/r3000/r3000_recompiler.inl
  cpu/r3000/disassemble.cpp
  cpu/psx_gte/psx_gte.h
  cpu/psx_gte/psx_gte.cpp
  video/psx_gpu/psx_gpu.h
  video/psx_gpu/psx_gpu.cpp
  video/psx_gpu/raster.cpp
  sound/psx_spu/psx_spu.h
  sound/psx_spu/psx_spu.cpp
  sound/psx_spu/mixer.cpp)

# The Texas Instruments TMS7000 family (the Exelvision EXL 100 and Exeltel) and its disassembler.
target_sources(vitrine_devices PRIVATE
  cpu/tms7000/tms7000.h
  cpu/tms7000/tms7000.inl
  cpu/tms7000/tms7000_disassembler.cpp
  cpu/tms7000/tms7000_disassembler.h)

# The Texas Instruments TMS3556 video display processor (the Exelvision EXL 100 and Exeltel).
target_sources(vitrine_devices PRIVATE
  video/tms3556/tms3556.cpp
  video/tms3556/tms3556.h)

# The single-board computers' parts: their processors, ports and display, and the files their programs come in.
target_sources(vitrine_devices PRIVATE
  cpu/cp1610/cp1610.h
  cpu/cp1610/cp1610_disassembler.cpp
  cpu/cp1610/cp1610_disassembler.h
  cpu/s2650/s2650.h
  cpu/s2650/s2650_disassembler.cpp
  cpu/s2650/s2650_disassembler.h
  cpu/hmcs40/hmcs40.h
  cpu/hmcs40/hmcs40_disassembler.cpp
  cpu/hmcs40/hmcs40_disassembler.h
  cpu/ucom4/ucom4.h
  cpu/ucom4/ucom4_disassembler.cpp
  cpu/ucom4/ucom4_disassembler.h
  cpu/sm510/sm510.h
  cpu/sm510/sm510_disassembler.cpp
  cpu/sm510/sm510_disassembler.h
  cpu/b6000/b6000.h
  cpu/b6000/b6000_disassembler.cpp
  cpu/b6000/b6000_disassembler.h
  cpu/tms1000/tms1000.h
  cpu/tms1000/tms1000_instructions.cpp
  cpu/tms1000/tms1000_instructions.h
  logic/pla/berkeley_pla.cpp
  logic/pla/berkeley_pla.h
  cpu/scmp/scmp.h
  cpu/scmp/scmp_disassembler.cpp
  cpu/scmp/scmp_disassembler.h
  io/mos6530/mos6530.cpp
  io/mos6530/mos6530.h
  storage/program/memory_image/memory_image.cpp
  storage/program/memory_image/memory_image.h
  storage/tape/formats/kim_tape/kim_tape.cpp
  storage/tape/formats/kim_tape/kim_tape.h
  video/dl1416/dl1416.cpp
  video/dl1416/dl1416.h)

# The HP Series 80's parts: HP's Capricorn processor, and the tape unit with the cartridge's image.
target_sources(vitrine_devices PRIVATE
  cpu/capricorn/capricorn.h
  cpu/capricorn/capricorn_disassembler.cpp
  cpu/capricorn/capricorn_disassembler.h
  storage/tape/formats/hti/hti_tape.cpp
  storage/tape/formats/hti/hti_tape.h
  io/hp82937/hp82937.cpp
  io/hp82937/hp82937.h
  storage/drives/hp_amigo/amigo_drive.cpp
  storage/drives/hp_amigo/amigo_drive.h
  storage/drives/hp_amigo/hp150_disk.h
  storage/drives/hp_amigo/hpib_lines.h
  storage/tape/hp1ma6/hp1ma6.cpp
  storage/tape/hp1ma6/hp1ma6.h)

# General Instrument's one-chip TV games: the AY-3-8500 / AY-3-8550 family.
target_sources(vitrine_devices PRIVATE
  games/ay38500/ay38500.cpp
  games/ay38500/ay38500.h)

# Test sources, collected by tests/CMakeLists.txt.
set(VITRINE_DEVICE_TESTS
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/music/tests/music_reader_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/program/amsdos/tests/amsdos_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/program/atari_dos/tests/atari_dos_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/program/headersave/tests/headersave_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/program/ordos/tests/ordos_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/program/vz/tests/vz_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/c64tap/tests/c64tap_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/nascom_cas/tests/nascom_cas_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/oric_tap/tests/oric_tap_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/x1_tape/tests/x1_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/games/ay38500/tests/ay38500_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/capricorn/tests/capricorn_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/hti/tests/hti_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/hp1ma6/tests/hp1ma6_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/tms9914/tests/tms9914_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/drives/hp_amigo/tests/amigo_drive_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/s2650/tests/s2650_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/cp1610/tests/cp1610_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/ay38800/tests/ay38800_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/ay38900/tests/ay38900_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/b6000/tests/b6000_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/hmcs40/tests/hmcs40_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/ucom4/tests/ucom4_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/sm510/tests/sm510_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/hlcd0488/tests/hlcd0488_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/lcd_glass/tests/lcd_glass_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/screen_artwork/tests/screen_artwork_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/scmp/tests/scmp_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/tms1000/tests/tms1000_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/logic/pla/tests/berkeley_pla_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/ins8154/tests/ins8154_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/mos6530/tests/mos6530_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/program/memory_image/tests/memory_image_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/kim_tape/tests/kim_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/dl1416/tests/dl1416_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bus/adamnet/tests/adamnet_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bus/apple2/block_card/tests/block_card_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bus/apple2/clock_card/tests/clock_card_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bus/apple2/mockingboard/tests/mockingboard_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bus/apple2/mouse_card/tests/mouse_card_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bus/apple2/parallel_card/tests/parallel_card_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bus/apple2/softcard/tests/softcard_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bus/apple2/videoterm/tests/videoterm_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bus/hexbus/tests/hexbus_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m6502/tests/m6502_harte_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m6502/tests/m6502_program_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m6502/tests/m6510_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m6502/tests/m6509_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/w65816/tests/w65816_program_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/w65816/tests/w65816_single_step_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m740/tests/m740_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z8000/tests/z8001_capture_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z8000/tests/z8001_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/upd7801/tests/upd7801_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/upd7810/tests/upd7810_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/adb_gs/tests/adb_gs_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/apple_rtc/tests/apple_rtc_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/es5503/tests/es5503_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/controllers/iwm/tests/iwm_disk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/controllers/lisa_fdc/tests/lisa_fdc_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/drives/twiggy/tests/twiggy_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/twiggy/tests/twiggy_image_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/mos6525/tests/mos6525_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/via6522/tests/via6522_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/mc6821/tests/mc6821_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/r800/tests/r800_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_fuse_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/ym2413/tests/ym2413_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_interrupt_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80n_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_exerciser_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/z80/tests/z80_disassembler_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/tests/sound_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/bus/nubus/tests/nubus_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/controllers/swim/tests/swim_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/a2r/tests/a2r_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m68705p3/tests/m68705p3_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m6805/tests/m6805_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m68hc05/tests/m68hc05_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/egret/tests/egret_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/mac_pmu/tests/mac_pmu_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/pseudovia/tests/pseudovia_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/dfac/tests/dfac_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/ariel/tests/ariel_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/asc/tests/asc_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/easc/tests/easc_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/ppc603/tests/ppc603_recompiler_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/ppc603/tests/ppc603_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/vr4300/tests/vr4300_recompiler_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/n64_rdp/tests/rdp_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/rsp/tests/rsp_recompiler_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/rsp/tests/rsp_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/vr4300/tests/vr4300_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/n64/tests/n64_header_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/recompiler/tests/recompiler_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/cuda/tests/cuda_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/dbdma/tests/dbdma_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/grand_central/tests/grand_central_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/i2c_registers/tests/i2c_registers_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/awacs/tests/awacs_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/scsi/controllers/mesh/tests/mesh_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/taos/tests/taos_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/scsi/controllers/ncr53c96/tests/ncr53c96_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/dafb/tests/dafb_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/mdc824/tests/mdc824_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/toby/tests/toby_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/dave/tests/dave_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/ay3891x/tests/ay3891x_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/nick/tests/nick_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/saa1099/tests/saa1099_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/sn76489/tests/sn76489_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/scc/tests/scc_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/pokey/tests/pokey_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/antic/tests/antic_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/gtia/tests/gtia_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/htmusic/tests/htmusic_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/tms5110/tests/tms5110_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/tms5220/tests/tms5220_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/sc01a/tests/sc01a_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/ym7128/tests/ym7128_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/ymz263/tests/ymz263_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/mm5445/tests/mm5445_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/sid/tests/sid_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/controllers/agat840/tests/agat840_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/agat/tests/agat_disk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/disk_protection_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/floppy_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/hard_disk/profile/tests/profile_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/hard_disk/apple_blocks/tests/apple_block_disk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/hard_disk/xt_fixed_disk/tests/xt_fixed_disk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/hard_disk/at_fixed_disk/tests/at_fixed_disk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/nib_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/nib/tests/nib_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/p64_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/p64/tests/p64_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/larken/tests/larken_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/sam_format_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/acorn_format_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/nvram/am29f040/tests/am29f040_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/nvram/at29c010/tests/at29c010_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/nvram/i28f008sa/tests/i28f008sa_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/dac/tests/dac8_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/pcd3311/tests/pcd3311_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/reverb/tests/freeverb_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/synth/tests/band_limited_synth_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/rtc/mm58167/tests/mm58167_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/rtc/mm58174/tests/mm58174_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/rtc/msm6242/tests/msm6242_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/rtc/msm5832/tests/msm5832_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/rtc/ds17887/tests/ds17887_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/ata/tests/ata_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/cbm_crt/tests/cbm_crt_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/atari_car/tests/atari_car_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/cpc/tests/cpc_cartridge_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/ibm_pcjr/tests/jr_cartridge_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/bs_memory/tests/bs_memory_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/exelmemoire/tests/exelmemoire_image_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/psion_datapack/tests/psion_datapack_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/ti99_rpk/tests/rpk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/timex_dck/tests/dck_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/x16_crt/tests/x16_crt_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/hd44780/tests/hd44780_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/nsc810/tests/nsc810_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/ide/tests/ide_channel_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/printer/cbm_serial_printer/tests/cbm_serial_printer_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/drives/luxor_55_21046/tests/luxor_55_21046_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/luxor/tests/abc_disk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/drives/cbm1541/tests/cbm1541_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/drives/cbm1551/tests/cbm1551_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/drives/cbm1571/tests/cbm1571_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/drives/cbm1581/tests/cbm1581_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/printer/epson_m160/tests/epson_m160_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/printer/game_boy_printer/tests/game_boy_printer_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/printer/serial_printer/tests/serial_printer_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/nvram/i2c_eeprom/tests/i2c_eeprom_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/nvram/pcd8572/tests/pcd8572_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/tube/tests/tube_ula_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/cia6526/tests/cia6526_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/csg4510/tests/csg4510_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m45gs02/tests/m45gs02_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/f018/tests/f018_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/uart4510/tests/uart4510_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/vic3/tests/vic3_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/vic4/tests/vic4_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/controllers/f011/tests/f011_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/flux_format_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/d81_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/d81/tests/d81_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/hxc_stream_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/wd1793_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/svi_cas/tests/svi_cas_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/wd1772_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/upd765_command_set_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/upd765_fdc_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/fsk_reader_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/c64tap_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/filesystems/cpm/tests/cpm_volume_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/filesystems/plus3dos/tests/plus3dos_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/tzx_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/csw_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/pzx_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/disk_info_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/uef_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/oric_tap_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/tape_protection_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/ega_vga/tests/ega_vga_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/crtc6845/tests/crtc6845_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/crtc6845/tests/crtc6845_counting_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/crt_monitor/tests/crt_monitor_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/dots/tests/dots_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/multisync_monitor/tests/multisync_monitor_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/vic2/tests/vic2_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/ted7360/tests/ted7360_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/tv_decoder/tests/tv_decoder_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/vera/tests/vera_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/rtc/mcp7940n/tests/mcp7940n_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/sd_card/tests/sd_card_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m6809/tests/m6809_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m6801/tests/m6801_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/mcs48/tests/mcs48_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/cop400/tests/cop400_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/pic165x/tests/pic165x_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/mm57109/tests/mm57109_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/mm5799/tests/mm5799_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/mn1400/tests/mn1400_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/amis2000/tests/amis2000_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/mb88xx/tests/mb88xx_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/smc1102/tests/smc1102_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/melps4/tests/melps4_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/mc6821/tests/pia6821_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/logic/mc6883/tests/mc6883_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/mc6847/tests/mc6847_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/tia/tests/tia_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/s2636/tests/s2636_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/s2637/tests/s2637_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/vector_screen/tests/vector_screen_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/i8244/tests/i8244_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/ef9340/tests/ef9340_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/gime/tests/gime_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/jvc_vdk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/cas_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/vic6560/tests/vic6560_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/adc0844/tests/adc0844_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/z80pio/tests/z80pio_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/tests/wavpack_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/i8080/tests/i8080_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/cdp1802/tests/cdp1802_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/cdp1863/tests/cdp1863_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/program/cosmac/tests/cosmac_program_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/cdp1861/tests/cdp1861_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/cdp1869/tests/cdp1869_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/tms6100/tests/tms6100_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/beeper/tests/beeper_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/hp82937/tests/hp82937_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/drives/hx5102/tests/hx5102_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/cdp1871/tests/cdp1871_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/program/comx/tests/comx_program_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/comx/tests/comx_disk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/i8080/tests/i8085_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/k1801vm1/tests/k1801vm1_factory_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/k1801vm1/tests/k1801vm1_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/k1801vm2/tests/k1801vm2_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/k1801vp014/tests/k1801vp014_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/controllers/k1801vp128/tests/k1801vp128_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/controllers/kmd/tests/kmd_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/controllers/rx01/tests/rx01_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/ie15/tests/ie15_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/bk_tape/tests/bk_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/newbrain_tape/tests/newbrain_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/mn1271/tests/mn1271_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/bmjr_tape/tests/bmjr_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/cjr/tests/cjr_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/mea8000/tests/mea8000_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/homelab_htp/tests/homelab_htp_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/ct2_tape/tests/ct2_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/orao_tap/tests/orao_tap_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/ep128_tape/tests/ep128_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/jr100_prg/tests/jr100_prg_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/l3_tape/tests/l3_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/s1_tape/tests/s1_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/k1801vp037/tests/k1801vp037_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/x86/tests/at_post_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/x86/tests/moo_reader.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/x86/tests/pc_bench.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/x86/tests/pc_post_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/x86/tests/protected_mode_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/x86/tests/x86_disassembler_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/x86/tests/x86_speed_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/x86/tests/x86_trace_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/x87/tests/x87_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/i80186/tests/i80186_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/mcs51/tests/mcs51_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/i80130/tests/i80130_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/i8256/tests/i8256_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/i80186_peripherals/tests/i80186_peripherals_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/msm5205/tests/msm5205_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/i80286/tests/i80286_sst_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/i80386/tests/i80386_sst_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/i80386/tests/i80386_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/i80386/tests/test386_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/i8086/tests/i8086_sst_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/i8086/tests/i8086_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/i8089/tests/i8089_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/mc6852/tests/mc6852_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/hc55516/tests/hc55516_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/victor9000/tests/victor_disk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/apridisk/tests/apridisk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/v30/tests/v30_sst_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/v30/tests/v30_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/amx_cpc_mouse/tests/amx_cpc_mouse_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/i8042/tests/i8042_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/msx_mouse/tests/msx_mouse_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/ps2_mouse/tests/ps2_mouse_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/i8237/tests/i8237_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/e0516/tests/e0516_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/msm58321/tests/msm58321_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/i8279/tests/i8279_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/mc68681/tests/mc68681_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/upd71071/tests/upd71071_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/rf5c68/tests/rf5c68_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/ym2612/tests/ym2612_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/ym2610/tests/ym2610_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/snk_lspc/tests/snk_lspc_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/cps1/tests/cps1_video_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/msm6295/tests/msm6295_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/qsound/tests/qsound_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/v810/tests/v810_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/vboy_vsu/tests/vboy_vsu_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/vboy_vip/tests/vboy_vip_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/v30mz/tests/v30mz_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/nvram/mbm29dl400/tests/mbm29dl400_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/rtc/s3511/tests/s3511_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/soc/aswan/tests/aswan_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/tlcs900h/tests/tlcs900h_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/lc86k/tests/lc86k_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/soc/lc8670/tests/lc8670_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/sm8500/tests/sm8500_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/h8300/tests/h8300_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/soc/h8_328/tests/h8_328_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/mangajuku/tests/mangajuku_cartridge_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/soc/sm8521/tests/sm8521_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/soc/tmp95c061/tests/tmp95c061_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/nvram/ngp_flash/tests/ngp_flash_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/t6w28/tests/t6w28_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/k1ge/tests/k1ge_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/superfx/tests/superfx_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/hg51b/tests/hg51b_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/upd7725/tests/upd7725_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/upd777/tests/upd777_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/spc700/tests/spc700_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/soc/snes_sound/tests/snes_sound_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/soc/s_cpu/tests/s_cpu_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/logic/sdd1/tests/sdd1_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/logic/spc7110/tests/spc7110_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/rtc/rtc4513/tests/rtc4513_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/soc/sa1/tests/sa1_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/snes_ppu/tests/snes_ppu_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/mcd212/tests/mcd212_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/soc/scc68070/tests/scc68070_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/rtc/mk48t08/tests/mk48t08_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/xa_adpcm/tests/xa_adpcm_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/optical/cdic/tests/cdic_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/optical/cr560b/tests/cr560b_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/dspp/tests/dspp_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/sh2/tests/sh7604_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/sh2/tests/sh7604_recompiler_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/sh2/tests/sh_disassembler_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/sh1/tests/sh7021_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/rh7500/tests/rh7500_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/upd937/tests/upd937_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/um6619/tests/um6619_sampler_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/um6618/tests/um6618_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/super_acan/tests/super_acan_cartridge_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/cartridge/loopy/tests/loopy_cartridge_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/jrisc/tests/jrisc_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/optical/laserdisc/tests/laser_disc_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/barcode/tests/barcode_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/optical/lc8951/tests/lc8951_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/optical/mitsumi_cd/tests/mitsumi_cd_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/memory_card/ds6417/tests/ds6417_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/memory_card/mega_cd/tests/mega_cd_backup_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/memory_card/memory_base/tests/memory_base_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/memory_card/psx/tests/psx_card_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/memory_card/saturn/tests/saturn_backup_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/memory_card/vmu/tests/vmu_flash_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/sega315_5641/tests/sega315_5641_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/i8259/tests/i8259_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/cuts/tests/cuts_interface_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/ez80f92/tests/ez80f92_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/ins8250/tests/ins8250_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/program/solos_ent/tests/solos_ent_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/controllers/h17/tests/h17_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/controllers/imsai_fif/tests/imsai_fif_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/imsai_dsk/tests/imsai_dsk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/avr8/tests/avr8_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/gigatron/tests/gigatron_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/lh5801/tests/lh5801_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/controllers/mits_dcdd/tests/mits_dcdd_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/mits_dsk/tests/mits_dsk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/controllers/northstar_mdsad/tests/mdsad_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/program/intel_hex/tests/intel_hex_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/h8d/tests/h8d_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/cuts_tape/tests/cuts_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/h8t/tests/h8t_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/terminal/h19/tests/h19_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/vdm1/tests/vdm1_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/scn2661/tests/scn2661_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/harddisk/image/tests/image_store_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/terminal/ascii_terminal/tests/ascii_terminal_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/i8155/tests/i8155_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/i8251/tests/i8251_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/im6402/tests/im6402_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/lk201/tests/lk201_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/mpu401/tests/mpu401_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/ym3802/tests/ym3802_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/upd4990a/tests/upd4990a_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/upd7220/tests/upd7220_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/huc6280_psg/tests/huc6280_psg_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/huc6260/tests/huc6260_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/huc6270/tests/huc6270_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/huc6230/tests/huc6230_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/scsi/nec_cd_fx/tests/nec_cd_fx_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/huc6261/tests/huc6261_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/huc6271/tests/huc6271_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/huc6272/tests/huc6272_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/soc/saturn_scu/tests/scu_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/scsp/tests/scsp_dsp_code_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/scsp/tests/scsp_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/optical/saturn_cd/tests/saturn_cd_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/saturn_vdp1/tests/vdp1_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/saturn_vdp2/tests/vdp2_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/huc6280/tests/huc6280_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/psx_spu/tests/psx_spu_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/psx_gpu/tests/psx_gpu_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/psx_gte/tests/psx_gte_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/r3000/tests/r3000_recompiler_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/r3000/tests/r3000_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/tms7000/tests/tms7000_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/tms3556/tests/tms3556_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/gamate_video/tests/gamate_video_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/hd44102/tests/hd44102_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/svision_lcd/tests/svision_lcd_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/svision_sound/tests/svision_sound_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/hd61830/tests/hd61830_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/msm6255/tests/msm6255_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/sed1520/tests/sed1520_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/upd7227/tests/upd7227_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/upd7759/tests/upd7759_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/recording/tests/tape_recording_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/ef9367/tests/ef9367_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/scn2674/tests/scn2674_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/scsi/xebec_s1410/tests/xebec_s1410_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/i8275/tests/i8275_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/i82730/tests/i82730_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/i8257/tests/i8257_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/rp5c15/tests/rp5c15_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/rk_cas/tests/rk_cas_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/spc1000_tape/tests/spc1000_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/mc1000_tape/tests/mc1000_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/pc_tape/tests/pc_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/laser500_tape/tests/laser500_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/laser_nic/tests/laser_nic_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/vector_tape/tests/vector_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/a5105_tape/tests/a5105_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/apple2_tape/tests/apple2_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/anadisk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/anadisk/tests/anadisk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/tests/copyqm_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/copyqm/tests/copyqm_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/cgd/tests/cgd_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/dti/tests/dti_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/trs80/tests/trs80_formats_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/iq151_tape/tests/iq151_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/ondra_tap/tests/ondra_tap_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/pmd85_tape/tests/pmd85_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/kc_cas/tests/kc_cas_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/tms9900/tests/tms9995_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/m100_co/tests/m100_co_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/hector_tape/tests/hector_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/astrocade/tests/astrocade_video_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/astrocade_io/tests/astrocade_sound_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/apf_tape/tests/apf_tape_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/tape/formats/bally_prg/tests/bally_prg_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/apf/tests/apf_disk_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/storage/floppy/formats/ccvf/tests/ccvf_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/tms5501/tests/tms5501_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/crt5027/tests/crt5027_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/ez80/tests/ez80_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/cpu/f8/tests/f8_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/f3853/tests/f3853_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/io/mk3870_timer/tests/mk3870_timer_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/uv201/tests/uv201_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/maria/tests/maria_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/sega315_5124/tests/sega315_5124_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/soc/atari_lynx/tests/atari_lynx_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/soc/game_boy/tests/game_boy_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/video/ppu2c02/tests/ppu2c02_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/rp2a03/tests/rp2a03_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/rp2c33/tests/rp2c33_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/vrc6/tests/vrc6_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/vrc7/tests/vrc7_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/n163/tests/n163_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/nvram/x24c01/tests/x24c01_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/games/mps7600/tests/mps7600_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/games/mm57100/tests/mm57100_tests.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/sound/sn76477/tests/sn76477_tests.cpp
  PARENT_SCOPE)

add_library(vitrine_ymopn STATIC sound/ymopn/ymopn.cpp sound/ymopn/ymopn.h)
target_link_libraries(vitrine_ymopn PUBLIC vitrine::emu PRIVATE ymfm)
vitrine_target_defaults(vitrine_ymopn)
target_link_libraries(vitrine_devices PUBLIC vitrine_ymopn)

add_library(vitrine_ym2151 STATIC sound/ym2151/ym2151.cpp sound/ym2151/ym2151.h)
target_link_libraries(vitrine_ym2151 PUBLIC vitrine::emu PRIVATE ymfm)
vitrine_target_defaults(vitrine_ym2151)
target_link_libraries(vitrine_devices PUBLIC vitrine_ym2151)

add_library(vitrine_ym2413 STATIC sound/ym2413/ym2413.cpp sound/ym2413/ym2413.h)
target_link_libraries(vitrine_ym2413 PUBLIC vitrine::emu PRIVATE ymfm)
vitrine_target_defaults(vitrine_ym2413)
target_link_libraries(vitrine_devices PUBLIC vitrine_ym2413)

add_library(vitrine_ym2610 STATIC sound/ym2610/ym2610.cpp sound/ym2610/ym2610.h)
target_link_libraries(vitrine_ym2610 PUBLIC vitrine::emu PRIVATE ymfm)
vitrine_target_defaults(vitrine_ym2610)
target_link_libraries(vitrine_devices PUBLIC vitrine_ym2610)

add_library(vitrine_ym2612 STATIC sound/ym2612/ym2612.cpp sound/ym2612/ym2612.h)
target_link_libraries(vitrine_ym2612 PUBLIC vitrine::emu PRIVATE ymfm)
vitrine_target_defaults(vitrine_ym2612)
target_link_libraries(vitrine_devices PUBLIC vitrine_ym2612)

add_library(vitrine_vrc7 STATIC sound/vrc7/vrc7.cpp sound/vrc7/vrc7.h)
target_link_libraries(vitrine_vrc7 PUBLIC vitrine::emu PRIVATE ymfm)
vitrine_target_defaults(vitrine_vrc7)
target_link_libraries(vitrine_devices PUBLIC vitrine_vrc7)

add_library(vitrine_ymopl STATIC sound/ymopl/ymopl.cpp sound/ymopl/ymopl.h)
target_link_libraries(vitrine_ymopl PUBLIC vitrine::emu PRIVATE ymfm)
vitrine_target_defaults(vitrine_ymopl)
target_link_libraries(vitrine_devices PUBLIC vitrine_ymopl)

add_library(vitrine_pc80s31 STATIC storage/drives/pc80s31/pc80s31.cpp storage/drives/pc80s31/pc80s31.h)
target_link_libraries(vitrine_pc80s31 PUBLIC vitrine::devices)
vitrine_target_defaults(vitrine_pc80s31)

# The Coleco Adam's ADAMnet: the master, keyboard, Digital Data Pack, disk and printer 6801 devices.
add_library(vitrine_adamnet STATIC
  bus/adamnet/adamnet.cpp
  bus/adamnet/adamnet.h
  bus/adamnet/ddp_image.cpp
  bus/adamnet/ddp_image.h)
target_link_libraries(vitrine_adamnet PUBLIC vitrine::devices)
vitrine_target_defaults(vitrine_adamnet)

# The 68000 family: Moira (cpu/m68000/moira, MIT, vendored unmodified). Moira binds its bus functions at compile time
# (MOIRA_VIRTUAL_API false: no virtual calls per access), so every machine that uses it builds its own copy in its own
# namespace and defines the hooks (read8, write16, sync...) in that namespace; cpu/m68000/moira_hooks.h supplies the
# ones a machine leaves alone. vitrine_add_moira(<library> <namespace> [extra MOIRA_* definitions]) makes that copy.
# The definitions reach only the library's direct users: link it PRIVATE, and keep Moira.h out of public headers.
set(VITRINE_MOIRA_DIR ${CMAKE_CURRENT_SOURCE_DIR}/cpu/m68000/moira CACHE INTERNAL "")
function(vitrine_add_moira library namespace)
  set(dir ${VITRINE_MOIRA_DIR})
  add_library(${library} STATIC
    ${dir}/Moira.cpp
    ${dir}/MoiraCore68000.cpp
    ${dir}/MoiraCore68010.cpp
    ${dir}/MoiraCore68020.cpp
    ${dir}/MoiraDebugger.cpp
    ${dir}/Cache/Cache.cpp
    ${dir}/FPU/MFloat80.cpp
    ${dir}/FPU/FpuEnv.cpp
    ${dir}/FPU/FpuEnvMath.cpp
    ${dir}/FPU/FpuFormats.cpp
    ${dir}/FPU/FPU.cpp
    ${dir}/MMU/MMU030.cpp
    ${dir}/MMU/MMU040.cpp)
  target_include_directories(${library} PUBLIC ${dir} ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/cpu/m68000)
  target_compile_features(${library} PUBLIC cxx_std_20)
  target_compile_definitions(${library} PUBLIC
    MOIRA_NAMESPACE=${namespace}
    MOIRA_VIRTUAL_API=false
    ${ARGN})
  if(MSVC)
    target_compile_options(${library} PRIVATE /utf-8 /Zc:__cplusplus /permissive- /W3 /wd4100 /wd4201 /wd4324 /wd4458
                                              /wd4127 /wd4702 /bigobj)
    target_compile_definitions(${library} PUBLIC NOMINMAX)
  else()
    target_compile_options(${library} PRIVATE -Wno-unused-parameter -Wno-unused-but-set-parameter
                                              -Wno-unused-but-set-variable -Wno-missing-field-initializers)
  endif()
endfunction()

# The SingleStepTests runner's copy (tests in cpu/m68000/tests): MAME's behaviour, against which the suite was recorded.
vitrine_add_moira(vitrine_moira_sst vitrine::m68000_sst
  MOIRA_COMPATIBILITY=MAME MOIRA_EMULATE_ADDRESS_ERROR=true MOIRA_EMULATE_BUS_ERROR=true MOIRA_NOTIFY_PC=true
  MOIRA_PRECISE_TIMING=true)

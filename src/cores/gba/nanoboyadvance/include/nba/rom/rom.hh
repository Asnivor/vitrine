// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/include/nba/rom/rom.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/common/compiler.hh>
#include <nba/common/punning.hh>
#include <nba/rom/backup/eeprom.hh>
#include <nba/rom/gpio/gpio.hh>
#include <nba/rom/tilt_sensor.hh>
#include <nba/integer.hh>
#include <nba/archive.hh>
#include <algorithm>
#include <memory>
#include <vector>

namespace nba {

/**
 * TODO:
 *  - emulate the EEPROM being selected and deselected at the start/end of burst transfers?
 *  - optimize EEPROM check away for lower-half ROM address space
 */

struct ROM {
  ROM() {}

  // (Vitrine) What saves is one of `sram` (a RAM or a flash memory, on the bus of its own) and `eeprom`.
  ROM(
    std::vector<u8>&& rom,
    std::unique_ptr<Backup>&& sram,
    std::unique_ptr<EEPROM>&& eeprom,
    std::unique_ptr<GPIO>&& gpio,
    std::unique_ptr<TiltSensor>&& tilt,
    u32 rom_mask = 0x01FF'FFFF
  )   : rom(std::move(rom))
      , backup_sram(std::move(sram))
      , backup_eeprom(std::move(eeprom))
      , gpio(std::move(gpio))
      , tilt(std::move(tilt))
      , rom_mask(rom_mask) {
    if(backup_eeprom) {
      if(this->rom.size() >= 0x0100'0001) {
        eeprom_mask = 0x01FF'FF00;
      } else {
        eeprom_mask = 0x0100'0000;
      }
    }
  }

  ROM(ROM const&) = delete;

  ROM(ROM&& other) {
    operator=(std::move(other));
  }

  auto operator=(ROM const&) -> ROM& = delete;

  auto operator=(ROM&& other) -> ROM& {
    std::swap(rom, other.rom);
    std::swap(backup_sram, other.backup_sram);
    std::swap(backup_eeprom, other.backup_eeprom);
    std::swap(gpio, other.gpio);
    std::swap(tilt, other.tilt);
    std::swap(rom_address_latch, other.rom_address_latch);
    std::swap(rom_mask, other.rom_mask);
    std::swap(eeprom_mask, other.eeprom_mask);
    return *this;
  }

  auto GetRawROM() -> std::vector<u8>& {
    return rom;
  }

  // What keeps its contents, for the host to save; nothing for a cartridge without.
  auto BackupMemory() -> std::span<u8> {
    return backup_sram ? backup_sram->Memory() : backup_eeprom ? backup_eeprom->Memory() : std::span<u8>{};
  }

  void Reset() {
    if(backup_sram) backup_sram->Reset();
    if(backup_eeprom) backup_eeprom->Reset();
    if(gpio) gpio->Reset();
    if(tilt) tilt->Reset();
    rom_address_latch = 0;
  }

  void Sync(Archive& archive);

  void SetEEPROMSizeHint(EEPROM::Size size) {
    if(backup_eeprom) {
      backup_eeprom->SetSizeHint(size);
    }
  }

  auto ALWAYS_INLINE ReadROM16(u32 address, bool sequential) -> u16 {
    address &= 0x01FF'FFFE;

    if(IsGPIO(address) && gpio->IsReadable()) [[unlikely]] {
      return gpio->Read(address);
    }

    if(IsEEPROM(address)) [[unlikely]] {
      return backup_eeprom->Read(0);
    }

    u16 data;

    if(!sequential) {
      // According to Reiner Ziegler official GBA cartridges latch A0 to A23 (not just A0 to A15)
      // "In theory, you can read an entire GBA ROM with just one non-sequential read (address 0) and all of the other
      //  reads as sequential so address counters must be used on most address lines to exactly emulate a GBA ROM.
      //  However, you only need to use address latch / counters on A0-A15 in order to satisfy the GBA since A16-A23 are always accurate."
      // Source: https://reinerziegler.de.mirrors.gg8.se/GBA/gba.htm#GBA%20cartridges
      rom_address_latch = address & rom_mask;
    }

    if(rom_address_latch < rom.size()) [[likely]] {
      data = read<u16>(rom.data(), rom_address_latch);
    } else {
      data = (u16)(rom_address_latch >> 1);
    }

    rom_address_latch = (rom_address_latch + sizeof(u16)) & rom_mask;
    return data;
  }

  auto ALWAYS_INLINE ReadROM32(u32 address, bool sequential) -> u32 {
    address &= 0x01FF'FFFC;

    if(IsGPIO(address) && gpio->IsReadable()) [[unlikely]] {
      auto lsw = gpio->Read(address|0);
      auto msw = gpio->Read(address|2);
      return (msw << 16) | lsw;
    }

    if(IsEEPROM(address)) [[unlikely]] {
      auto lsw = backup_eeprom->Read(0);
      auto msw = backup_eeprom->Read(0);
      return (msw << 16) | lsw;
    }

    u32 data;

    if(!sequential) {
      rom_address_latch = address & rom_mask;
    }

    if(rom_address_latch < rom.size()) [[likely]] {
      data = read<u32>(rom.data(), rom_address_latch);
    } else {
      const u16 lsw = (u16)(rom_address_latch >> 1);
      const u16 msw = (u16)(lsw + 1);

      data = (msw << 16) | lsw;
    }

    rom_address_latch = (rom_address_latch + sizeof(u32)) & rom_mask;
    return data;
  }

  void ALWAYS_INLINE WriteROM(u32 address, u16 value, bool sequential) {
    address &= 0x01FF'FFFE;

    if(IsGPIO(address)) {
      gpio->Write(address, value);
    }

    if(IsEEPROM(address)) {
      backup_eeprom->Write(0, value);
    } else if(!sequential) {
      // @todo: confirm that a) EEPROM accesses do not update the latched address (or that it doesn't matter) and that b) writes do update the latch.
      rom_address_latch = address & rom_mask;
    }
  }

  auto ALWAYS_INLINE ReadSRAM(u32 address) -> u8 {
    if(tilt) {
      return tilt->Read(address);
    }
    if(backup_sram != nullptr) [[likely]] {
      return backup_sram->Read(address & 0x0EFF'FFFF);
    }
    return 0xFF;
  }

  void ALWAYS_INLINE WriteSRAM(u32 address, u8 value) {
    if(tilt) {
      tilt->Write(address, value);
    }
    if(backup_sram != nullptr) [[likely]] {
      backup_sram->Write(address & 0x0EFF'FFFF, value);
    }
  }

private:
  bool ALWAYS_INLINE IsGPIO(u32 address) {
    return gpio && address >= 0xC4 && address <= 0xC8;
  }

  bool ALWAYS_INLINE IsEEPROM(u32 address) {
    return backup_eeprom && (address & eeprom_mask) == eeprom_mask;
  }

  std::vector<u8> rom;
  std::unique_ptr<Backup> backup_sram;
  std::unique_ptr<EEPROM> backup_eeprom;
  std::unique_ptr<GPIO> gpio;
  std::unique_ptr<TiltSensor> tilt;

  u32 rom_address_latch = 0;
  u32 rom_mask = 0;
  u32 eeprom_mask = 0;
};

} // namespace nba

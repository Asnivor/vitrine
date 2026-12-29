// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder, Phill Harvey-Smith
// Derived from: MAME @ db241df3f0 src/devices/bus/ql/trumpcard.cpp (the memory map and the drive control register)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <vector>

namespace vitrine::cores::ql {

// Miracle Systems' Trump Card: up to 768K of RAM, a WD1772 for two 3.5" drives and a 32K ROM with the disk driver and
// Toolkit II. After a reset its RAM fills everything from $40000 so the QL can size it. The ROM then shows at $C0000
// from the QL's first look for a cartridge until the card is entered through $10000.
class TrumpCard {
public:
  static constexpr std::size_t kRomSize = 32 * 1024;

  TrumpCard(std::vector<std::uint8_t> rom, std::size_t ram_bytes, int clock);

  void reset();
  void advance(int cycles) { controller_.clock(cycles); }

  // Whether the card answers at an address, and what it gives. The cartridge port's addresses only change the map.
  [[nodiscard]] bool claims(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  std::uint8_t read(std::uint32_t address);
  void write(std::uint32_t address, std::uint8_t value);
  void cartridge_read() { rom_high_ = true; }

  std::array<devices::FloppyDrive, 2> drives{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35),
                                             devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35)};

  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }
  void sync_state(emu::StateArchive& archive);

private:
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  devices::Wd1772 controller_;
  bool rom_high_ = false;
};

} // namespace vitrine::cores::ql

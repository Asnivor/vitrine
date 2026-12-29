// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/flux_station.h"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace vitrine::cores::exl100 {

// The Exeldisk: a 3.5-inch drive in a box with a WD177x, 40 KB of RAM, its own ROM and a socket for the cartridge, with
// a second drive as an extra. Exelvision's ExelDOS manual gives the memory; the ports and their bits are worked out
// from the ROM (docs/exl100.md).
class DiskUnit {
public:
  static constexpr std::size_t kRomSize = 8192;

  DiskUnit(std::vector<std::uint8_t> rom, std::int64_t clock_hz);

  void attach(SlotBay& bay) { station_.attach(bay); }
  void power_on();
  // The clock of a machine that is reset starts again at nought.
  void reset();
  void catch_up(std::int64_t now) { station_.catch_up(now); }

  [[nodiscard]] static bool decodes_port(std::uint16_t address) { return address >= kControl && address <= kReadBack; }
  [[nodiscard]] std::uint8_t read_port(std::uint16_t address, std::int64_t now);
  void write_port(std::uint16_t address, std::uint8_t value, std::int64_t now);
  // The chip's DRQ, which the machine reads as bit 1 of its port A.
  [[nodiscard]] bool data_request(std::int64_t now);

  // What the unit puts at an address, or nothing. `page` is bit 2 of the machine's port B.
  [[nodiscard]] std::optional<std::uint8_t> read(std::uint16_t address, bool page) const;
  // True if the unit's RAM took the byte.
  bool write(std::uint16_t address, std::uint8_t value, bool page);

  [[nodiscard]] FluxStation& station() { return station_; }
  [[nodiscard]] const FluxStation& station() const { return station_; }
  [[nodiscard]] std::array<std::uint8_t, 0xA000>& ram() { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint16_t kControl = 0x0140, kReadBack = 0x0143;

  [[nodiscard]] std::optional<std::size_t> ram_offset(std::uint16_t address, bool page) const;

  std::vector<std::uint8_t> rom_;
  FluxStation station_;
  std::array<std::uint8_t, 0xA000> ram_{}; // 32 KB for 0200 to 7FFF, then 8 KB for D000 to EFFF
  std::uint8_t control_ = 0;
  std::uint8_t latch_ = 0;
};

} // namespace vitrine::cores::exl100

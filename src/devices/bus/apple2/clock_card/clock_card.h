// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/bus/apple2/clock_card/firmware.h"
#include "devices/io/upd1990a/upd1990a.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// A clock card for the Apple II's slot 5, which ProDOS finds and uses by itself. See README.md.
class ClockCard {
public:
  explicit ClockCard(const StartTime& start) { chip_.start(start); }

  void advance(int cycles, int frequency) { chip_.advance(cycles, frequency); }

  [[nodiscard]] static std::uint8_t rom(std::uint8_t offset) { return kClockCardFirmware[offset]; }
  [[nodiscard]] std::uint8_t read_port() const { return chip_.output() ? 0x80 : 0; }
  void write_port(std::uint8_t value) {
    const int command = value >> 3 & 7;
    const int data = value & 1;
    chip_.pins(command | data << 3, (value & 4) != 0, (value & 2) != 0);
  }

  void sync_state(emu::StateArchive& ar) { chip_.sync_state(ar); }

private:
  Upd1990a chip_;
};

} // namespace vitrine::devices

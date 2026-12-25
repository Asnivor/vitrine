// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/i8251/i8251.h"
#include "devices/terminal/h19/h19.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores {

// An 8251 on a serial board with the H19 at the other end of its line: IMSAI's SIO-2, Heath's H8-5. Time is the
// terminal's crystal's.
class UsartPort {
public:
  explicit UsartPort(int baud) : clocks_(devices::H19Terminal::kClockHz / (baud * kClocksPerBit)) {}

  void reset() { chip_.reset(); }
  // The data are at the even address, the status and the control at the odd one.
  [[nodiscard]] std::uint8_t read(int address) { return (address & 1) == 0 ? chip_.read_data() : chip_.status(); }
  void write(int address, std::uint8_t value);
  // Moves what is on the line; `terminal` may be none.
  void run_to(std::int64_t clock, devices::H19Terminal* terminal);
  [[nodiscard]] bool received() const { return chip_.receive_ready(); }
  void sync_state(emu::StateArchive& archive) { chip_.sync_state(archive); }

private:
  static constexpr int kClocksPerBit = 16;

  devices::I8251 chip_;
  int clocks_;
};

} // namespace vitrine::cores

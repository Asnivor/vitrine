// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/mc6850/mc6850.h"
#include "devices/terminal/h19/h19.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::altair {

// One of the two MC6850s of MITS' 88-2SIO, whose line passes bit by bit. Time
// is the terminal's crystal's.
class AciaPort {
public:
  explicit AciaPort(int baud) : bit_clocks_(devices::H19Terminal::kClockHz / baud) {}

  void power_on();
  [[nodiscard]] std::uint8_t read(int address) { return chip_.read(address); }
  void write(int address, std::uint8_t value) { chip_.write(address, value); }
  // Moves what is on the line; `terminal` may be none.
  void run_to(std::int64_t clock, devices::H19Terminal* terminal);
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kCharacterBits = 10; // with a start and a stop bit

  devices::Mc6850 chip_;
  int bit_clocks_;
  bool sending_ = false;
  std::uint8_t sent_ = 0;
  std::int64_t send_end_ = 0;
  std::uint16_t arriving_ = 0; // the bits still to come, the next lowest
  int bits_left_ = 0;
  std::int64_t next_bit_ = 0;
};

} // namespace vitrine::cores::altair

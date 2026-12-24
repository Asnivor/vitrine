// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/i8251/i8251.h"
#include "devices/io/mc6850/mc6850.h"
#include "devices/terminal/h19/h19.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::altair {

// The serial boards between the bus and the terminal. Time is the terminal's crystal's.

// One of the two MC6850s of MITS' 88-2SIO, whose line passes bit by bit.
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

// One of the two 8251s of IMSAI's SIO-2.
class UsartPort {
public:
  explicit UsartPort(int baud) : clocks_(devices::H19Terminal::kClockHz / (baud * kClocksPerBit)) {}

  void power_on() { chip_.reset(); }
  // The data are at the even address, the status and the control at the odd one.
  [[nodiscard]] std::uint8_t read(int address) { return (address & 1) == 0 ? chip_.read_data() : chip_.status(); }
  void write(int address, std::uint8_t value);
  void run_to(std::int64_t clock, devices::H19Terminal* terminal);
  void sync_state(emu::StateArchive& archive) { chip_.sync_state(archive); }

private:
  static constexpr int kClocksPerBit = 16;

  devices::I8251 chip_;
  int clocks_;
};

} // namespace vitrine::cores::altair

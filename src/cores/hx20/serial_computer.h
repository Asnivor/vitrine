// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::hx20 {

// Another computer on the RS-232 port, as people put listings into an HX-20: when the machine opens the port it sends its
// text file, with a carriage return and a line feed at each line's end and control-Z at the last, and waits while the
// machine's RTS says to. The HX-20 receives in software, so this is the line itself, bit by bit: eight data bits, no
// parity and two stop bits.
class SerialComputer {
public:
  SerialComputer(int clock_hz, int baud);

  void insert(std::span<const std::uint8_t> file);
  // The machine's driver, which is its DTR, and its RTS. Each time the driver goes on the file starts again.
  void set_lines(bool driver, bool request);
  void advance(int cycles);

  // The level of the machine's RXD: high between bytes.
  [[nodiscard]] bool level() const { return level_; }

  void rewind();
  void sync_state(emu::StateArchive& archive);

private:
  void next_bit();

  const int clock_hz_;
  const int baud_;
  std::vector<std::uint8_t> text_;
  std::uint32_t position_ = 0;
  std::int64_t to_bit_ = 0; // cycles times the rate
  int bit_ = 0;             // the next in the byte's frame; 0: between bytes
  bool driver_ = false;
  bool request_ = false;
  bool level_ = true;
};

} // namespace vitrine::cores::hx20

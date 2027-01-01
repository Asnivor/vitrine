// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <vector>

namespace vitrine::devices {

// A serial (RS232) printer's receiver: a UART taking 8 data bits, least significant first, between a start bit
// (space, 0) and a stop bit (mark, 1), at a fixed baud rate. The machine tells it each time it writes its TXD line,
// with the time in its own clock; nothing runs between writes. Each bit is sampled in its middle (start + 1.5, 2.5 ...
// bit times), and a byte whose stop bit reads space is dropped (a framing error), as a receiver would.
class SerialPrinter {
public:
  // `clock_hz`: the clock `time` counts in; `baud`: the printer's rate.
  SerialPrinter(std::uint32_t clock_hz, std::uint32_t baud);

  void power_on();

  // The TXD line at `time` (mark is true). Times only go forwards.
  void line(std::int64_t time, bool mark);
  // Takes the samples due up to `time` (a frame's end).
  void advance(std::int64_t time);

  // The bytes received since the last clear_printed() (output only: never part of the state).
  [[nodiscard]] const std::vector<std::uint8_t>& printed() const { return printed_; }
  void clear_printed() { printed_.clear(); }

  void sync_state(emu::StateArchive& ar);

  static constexpr std::size_t kPrintedRoom = 32768;

private:
  // the time of sample `n` (0-7 the data bits, 8 the stop bit) after the start edge
  [[nodiscard]] std::int64_t sample_time(int n) const;

  std::uint32_t clock_hz_;
  std::uint32_t baud_;
  bool mark_ = true;           // the line now
  bool receiving_ = false;     // a start bit was seen
  std::int64_t start_ = 0;     // its falling edge
  std::uint8_t bit_ = 0;       // the next sample (0 the start bit, 1-8 data, 9 stop)
  std::uint8_t shift_ = 0;
  std::vector<std::uint8_t> printed_;
};

} // namespace vitrine::devices

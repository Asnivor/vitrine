// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/bit_serial_line.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::p2000t {

// The printer on the serial connector. The monitor ROM sends each character a bit at a time on port 10h's bit 7, which
// is the line turned over: a start bit, eight data bits and a stop bit. Port 20h's bit 1 is low while the printer is
// ready, and the strap on bit 0 tells the ROM the speed: 300 baud, or 1200 with it high.
class LinePrinter final : public emu::Printer {
public:
  static constexpr std::uint8_t kFastStrap = 0x01;

  explicit LinePrinter(std::int64_t clock_hz) : line_(clock_hz, kBaud) {
    printed_.reserve(kRoom);
    line_.power_on();
  }

  void begin_frame() { printed_.clear(); }
  void set_line(bool low, std::int64_t now) { line_.set_output(!low, false, now, this); }
  void run_to(std::int64_t now) { line_.run_to(now, this); }

  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("printer", 1, [&] { line_.sync_state(archive); });
  }

private:
  friend class cores::BitSerialLine;
  static constexpr int kBaud = 1200;
  static constexpr std::size_t kRoom = 64; // more than the line can bring in a frame

  bool take_sent(std::uint8_t&) { return false; } // it never answers
  void receive(std::uint8_t value) {
    if (printed_.size() < kRoom) {
      printed_.push_back(value);
    }
  }

  BitSerialLine line_;
  std::vector<std::uint8_t> printed_;
};

} // namespace vitrine::cores::p2000t

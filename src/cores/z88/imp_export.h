// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/z88/blink.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::z88 {

// A computer on the serial port that sends a file to the Z88's Imp-Export popdown, at its 9600 baud: ESC N and the
// name, ESC F and the contents, bytes that aren't text as ESC B and two hexadecimal digits, ESC E, and ESC Z for the
// end of the batch. It waits for the machine's RTS and heeds its XON and XOFF.
class ImpExport {
public:
  void insert(std::span<const std::uint8_t> file, std::string_view name);
  void rewind();

  [[nodiscard]] bool sending() const { return position_ < stream_.size(); }
  void tick(Blink& blink) {
    if (--byte_left_ <= 0) {
      byte_left_ = kCyclesPerByte;
      step(blink);
    }
  }
  // A byte came from the machine. True if it was for the transfer, not for whoever prints.
  bool heard(std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kCyclesPerByte = kClockHz / 960;

  void step(Blink& blink);

  std::vector<std::uint8_t> stream_;
  std::uint32_t position_ = 0;
  int byte_left_ = kCyclesPerByte;
  bool held_ = false; // XOFF
};

} // namespace vitrine::cores::z88

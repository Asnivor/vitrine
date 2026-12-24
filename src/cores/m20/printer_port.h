// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <optional>

namespace vitrine::cores::m20 {

// The parallel printer port, an 8255 used one way: port A is an output with a handshake (mode 1), port B has the
// printer's lines and two of the serial port's, and port C the handshake and the strobe. The printer, if there is one,
// takes a character as soon as it is given and is always ready.
class PrinterPort {
public:
  explicit PrinterPort(bool connected) : connected_(connected) {}

  void reset();
  [[nodiscard]] std::uint8_t read(int reg) const;
  // Gives the character that the write makes the printer take.
  std::optional<std::uint8_t> write(int reg, std::uint8_t value);
  // Port C's bit 3, the 8255's interrupt request.
  [[nodiscard]] bool interrupt() const { return interrupts_ && !full_; }

  void sync_state(emu::StateArchive& archive);

private:
  std::optional<std::uint8_t> set_lines(std::uint8_t value);

  bool connected_;
  std::uint8_t data_ = 0;
  std::uint8_t lines_ = 0; // port C as written
  bool full_ = false;      // a character waits for its strobe
  bool interrupts_ = false;
};

} // namespace vitrine::cores::m20

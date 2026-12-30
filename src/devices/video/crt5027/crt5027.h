// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Aaron Giles
// Derived from: MAME @ db241df3f0 src/devices/video/tms9927.cpp, tms9927.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   The registers and what they mean; the machine draws the lines, and no screen or timer of the host is involved. The
//   last row shown is kept as one counter, which the scroll command advances, instead of being derived again from its
//   register each time another one is written.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// SMC's CRT 5027 video timer and controller, which Texas Instruments made as the TMS9927: the counters of a character
// display, its cursor, and scrolling by whole rows.
class Crt5027 {
public:
  void reset() {
    registers_.fill(0);
    last_row_ = 0;
    running_ = false;
  }

  void write(int address, std::uint8_t value) {
    switch (address & 0x0F) {
    case 0x06:
      last_row_ = static_cast<std::uint8_t>(value & kRowMask);
      break;
    case 0x0A:
      running_ = false;
      break;
    case 0x0B:
      last_row_ = static_cast<std::uint8_t>((last_row_ + 1) % rows());
      break;
    case 0x0C:
    case 0x0D:
      registers_[static_cast<std::size_t>((address & 0x0F) - 0x0C + 7)] = value;
      break;
    case 0x0E:
      running_ = true;
      break;
    default:
      // 7 and F would load the registers from a PROM on the chip's own bus
      if ((address & 0x0F) < 6) {
        registers_[static_cast<std::size_t>(address & 0x0F)] = value;
      }
      break;
    }
  }
  [[nodiscard]] std::uint8_t read(int address) const {
    switch (address & 0x0F) {
    case 0x08:
      return registers_[8];
    case 0x09:
      return registers_[7];
    default:
      return 0xFF;
    }
  }

  // Between the reset and the start commands nothing is shown.
  [[nodiscard]] bool running() const { return running_; }

  [[nodiscard]] int line_characters() const { return registers_[0] + 1; }
  [[nodiscard]] int lines_per_row() const { return ((registers_[2] >> 3) & 0x0F) + 1; }
  [[nodiscard]] int columns() const {
    constexpr std::array<int, 8> kColumns = {20, 32, 40, 64, 72, 80, 96, 132};
    return kColumns[registers_[2] & 7];
  }
  [[nodiscard]] int rows() const { return (registers_[3] & kRowMask) + 1; }
  [[nodiscard]] int frame_lines() const { return registers_[4] * 2 + 256 + ((registers_[1] & 0x80) != 0 ? 257 : 0); }
  // The lines from the start of the vertical sync to the first row.
  [[nodiscard]] int first_line() const { return registers_[5]; }

  // The row of the memory at the top of the picture.
  [[nodiscard]] int top_row() const { return (last_row_ + 1) % rows(); }
  [[nodiscard]] int cursor_column() const { return registers_[7]; }
  [[nodiscard]] int cursor_row() const { return registers_[8] & kRowMask; } // in the memory

  void sync_state(emu::StateArchive& archive) {
    archive.section("CRT5027", 1, [&] {
      archive.sync_array("registers", std::span(registers_));
      archive.sync("last_row", last_row_);
      archive.sync("running", running_);
    });
  }

private:
  static constexpr std::uint8_t kRowMask = 0x3F;

  std::array<std::uint8_t, 9> registers_{};
  std::uint8_t last_row_ = 0;
  bool running_ = false;
};

} // namespace vitrine::devices

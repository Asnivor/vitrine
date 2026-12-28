// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Sandro Ronco
// Derived from: MAME @ db241df3f0 src/devices/video/sed1520.cpp and sed1520.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Epson's SED1520, which drives a dot-matrix LCD from its own memory: four pages of eighty bytes, a byte to a column of
// eight dots with the top one in bit 0. The machine draws the dots.
//
// Not modelled: the time a command takes (it is never busy) and the duty. The order of the columns (ADC) is kept, and
// is for the machine to heed, which knows how the glass is wired.
class Sed1520 {
public:
  static constexpr int kColumns = 80;
  static constexpr int kRows = 32;

  void reset();

  void write_command(std::uint8_t value);
  void write_data(std::uint8_t value);
  [[nodiscard]] std::uint8_t status() const;
  // What was asked for last: the byte at the pointer comes with the next reading.
  [[nodiscard]] std::uint8_t read_data();
  [[nodiscard]] std::uint8_t peek_data() const { return latch_; }

  [[nodiscard]] bool lit(int column, int row) const;
  [[nodiscard]] bool reversed() const { return reversed_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kPages = kRows / 8;

  [[nodiscard]] std::size_t place() const { return std::size_t{page_} * kColumns + column_; }

  std::array<std::uint8_t, static_cast<std::size_t>(kColumns) * kPages> memory_{};
  std::uint8_t page_ = 0;
  std::uint8_t column_ = 0;
  std::uint8_t kept_column_ = 0; // where a reading and writing of the same bytes began
  std::uint8_t start_line_ = 0;
  std::uint8_t latch_ = 0;
  bool on_ = false;
  bool reversed_ = false;
  bool modifying_ = false;
  bool static_ = false; // every dot driven, to save power
};

} // namespace vitrine::devices

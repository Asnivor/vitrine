// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>

namespace vitrine::devices {

// NEC text controller. The host requests a row, feeds bytes from the 8257
// and latches the row at its first raster. The character generator is external.
class Upd3301 {
public:
  void write(bool command, std::uint8_t value);
  std::uint8_t status();
  void begin_frame();
  void request(int row);
  bool requesting() const { return remaining_ > 0; }
  void accept(std::uint8_t value);
  void latch(int row);
  int height() const { return (format_[2] & 31) + 1; }
  // The frame the programmed format describes: the display rows, then the vertical retrace rows (the reset
  // command's fourth parameter, bits 5-7, plus one), all of height() rasters. False until a reset command has
  // received all five parameters.
  int rows() const { return (format_[1] & 63) + 1; }
  int retrace_rows() const { return ((format_[3] >> 5) & 7) + 1; }
  bool programmed() const { return programmed_; }
  int colour(int column) const { return colours_[column] >> 5; }
  int pattern(int column, int scan, std::span<const std::uint8_t, 2048> font, bool high) const;
  void sync_state(emu::StateArchive& archive);

private:
  int columns() const;
  int attributes() const;
  std::array<std::uint8_t, 5> format_{78, 24, 7, 0, 19};
  std::array<std::uint8_t, 120> buffer_{};
  std::array<std::uint8_t, 80> characters_{}, colours_{}, effects_{};
  std::array<std::uint8_t, 2> cursor_{};
  std::uint8_t colour_ = 0xE8, effect_ = 0;
  int command_ = 0, index_ = 0, remaining_ = 0, received_ = 0;
  int row_ = 0, blink_ = 0, status_ = 0;
  bool reverse_ = false, cursor_on_ = false, programmed_ = false;
};

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Lennart Benschop (MIT, licenses/MIT-agon-vdp.txt)
//
// Derived from: agon-vdp v2.16.0 video/agon_ttxt.h

#pragma once

#include "cores/agon/vdp_canvas.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::agon {

// Mode 7: a teletext page of 40 by 25 characters, drawn by the program instead of a chip.
class Teletext {
public:
  static constexpr int kColumns = 40;
  static constexpr int kRows = 25;
  static constexpr int kWidth = 16;
  static constexpr int kHeight = 19;

  explicit Teletext(Canvas& canvas) : canvas_(&canvas) {}

  void start();
  void set_window(Rect window) { window_ = window; } // in characters
  [[nodiscard]] std::uint8_t character(int x, int y) const;
  void draw(int x, int y, std::uint8_t character);
  void clear();
  void scroll(int dx, int dy); // by one character
  void flash();

  void sync_state(emu::StateArchive& ar);

private:
  enum Flag : std::uint8_t { Flash = 1, Conceal = 2, Tall = 4, Graphics = 8, Separate = 16, Hold = 32, LowerHalf = 64 };
  enum class Task : std::uint8_t { Scan, Update, Flash, Repaint };
  enum class Part : std::uint8_t { Whole, Upper, Lower };

  [[nodiscard]] bool has(Flag flag) const { return (flags_ & flag) != 0; }
  void set(Flag flag, bool on) { flags_ = static_cast<std::uint8_t>(on ? flags_ | flag : flags_ & ~flag); }
  [[nodiscard]] bool whole_window() const {
    return window_.x1 == 0 && window_.y1 == 0 && window_.x2 == kColumns - 1 && window_.y2 == kRows - 1;
  }
  [[nodiscard]] std::uint8_t& at(int column, int row) {
    return page_[static_cast<std::size_t>(row * kColumns + column)];
  }
  [[nodiscard]] std::uint8_t glyph_of(std::uint8_t character) const;
  void show(int column, int row, std::uint8_t glyph);
  void process(int row, int column, Task task);
  void repaint();

  Canvas* canvas_;
  std::array<std::uint8_t, kColumns * kRows> page_{};
  std::array<std::uint8_t, kRows> tall_{}; // 1: the upper half of double height, 2: the lower
  Rect window_{0, 0, kColumns - 1, kRows - 1};
  int last_row_ = -1;
  int last_column_ = -1;
  std::uint8_t flags_ = 0;
  Part part_ = Part::Whole;
  Colour ink_ = 0x3F;
  Colour paper_ = 0;
  bool flash_on_ = false;
};

} // namespace vitrine::agon

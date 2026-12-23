// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Processor Technology's video display, sold as the VDM-1 card and built into the Sol-20: 16 lines of 64 characters
// from 1K of memory, each character in a cell of 9 dots by 13 lines, with a register that says which line of memory is at
// the top. The machine asks for the picture a scan line at a time.
class Vdm1 {
public:
  static constexpr int kColumns = 64;
  static constexpr int kRows = 16;
  static constexpr int kCellWidth = 9;
  static constexpr int kCellHeight = 13;
  static constexpr int kWidth = kColumns * kCellWidth;
  static constexpr int kHeight = kRows * kCellHeight;
  static constexpr std::size_t kMemorySize = static_cast<std::size_t>(kColumns) * kRows;
  static constexpr std::size_t kFontSize = 2048; // a Motorola MCM6574 or MCM6575

  // The switches on the board.
  enum class Cursor : std::uint8_t { None, Solid, Blinking };
  struct Switches {
    Cursor cursor = Cursor::Blinking; // of the characters with their high bit set
    bool blank_controls = false;      // characters below 20h aren't shown
    bool reversed = false;            // black on white
  };

  void set_font(std::span<const std::uint8_t> font);
  void set_switches(const Switches& switches) { switches_ = switches; }

  [[nodiscard]] std::uint8_t read(std::uint16_t address) const { return memory_[address % kMemorySize]; }
  void write(std::uint16_t address, std::uint8_t value) { memory_[address % kMemorySize] = value; }
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }

  // The scroll port: which line of memory is at the top, and how many lines from the top stay dark.
  void write_scroll(std::uint8_t value) { scroll_ = value; }
  // Once a frame, for the cursors' blinking.
  void frame() { ++frame_; }

  // One of the picture's 208 scan lines: kWidth dots of `ink` or `paper`.
  void draw_line(int line, std::uint32_t ink, std::uint32_t paper, std::uint32_t* out) const;
  // Whether the screen's edges are lit too.
  [[nodiscard]] bool reversed() const { return switches_.reversed; }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::uint16_t dots(std::uint8_t character, int line) const;

  std::array<std::uint8_t, kMemorySize> memory_{};
  std::vector<std::uint8_t> font_;
  Switches switches_;
  std::uint8_t scroll_ = 0;
  std::uint32_t frame_ = 0;
};

} // namespace vitrine::devices

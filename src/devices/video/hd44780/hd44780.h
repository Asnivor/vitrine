// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Sandro Ronco
// Derived from: MAME @ db241df3f0
//               src/devices/video/hd44780.cpp (the address counter, the instructions and their times)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// Hitachi's HD44780, the character LCD controller that nearly every small text display has or copies: 80 characters
// of memory on one or two lines, a generator in ROM and eight characters of the program's own. The machine arranges the
// characters on its glass and asks for their dots.
class Hd44780 {
public:
  static constexpr int kCharacterWidth = 5;
  static constexpr std::size_t kFontSize = 4096; // sixteen rows for each of 256 codes, bit 4 on the left

  // `clock_hz` is what advance() counts in.
  explicit Hd44780(int clock_hz, int oscillator_hz = 270'000);
  // Throws std::runtime_error unless it is kFontSize.
  void set_font(std::vector<std::uint8_t> font);

  void reset(); // the chip's own, as its supply comes on
  void advance(int cycles);

  // The register select line is `data`.
  std::uint8_t read(bool data);
  void write(bool data, std::uint8_t value);
  [[nodiscard]] std::uint8_t status() const;

  [[nodiscard]] int lines() const { return lines_; }
  [[nodiscard]] int character_height() const { return character_height_; }
  // The dots of one row of the character at a place on the glass, with the cursor; 0 while the display is off.
  [[nodiscard]] std::uint8_t dots(int line, int position, int row) const;
  // The code of the character at a place on the glass, whatever the display is switched to: for tests and tools.
  [[nodiscard]] std::uint8_t character(int line, int position) const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kCharacters = 80;
  static constexpr int kSecondLine = 0x40;

  void execute(std::uint8_t instruction);
  void set_function(std::uint8_t instruction);
  void write_data(std::uint8_t value);
  void home();
  void busy_for(int oscillator_cycles);
  void move_address(int step);
  void wrap_address();
  void shift_display(int step);
  [[nodiscard]] std::uint8_t memory() const;

  const int clock_hz_;
  const int oscillator_hz_;
  const int blink_period_;
  std::vector<std::uint8_t> font_;
  std::array<std::uint8_t, 128> text_{}; // DDRAM; two lines are at &00 and &40
  std::array<std::uint8_t, 64> user_{};  // CGRAM
  int address_ = 0;
  bool user_selected_ = false;
  bool display_on_ = false;
  bool cursor_on_ = false;
  bool blink_on_ = false;
  bool shift_on_ = false;
  int step_ = 1;
  bool wide_bus_ = true;  // eight bits
  bool low_half_ = false; // of a byte, on a four-bit bus
  std::uint8_t high_half_ = 0;
  int lines_ = 1;
  int character_height_ = 8;
  int shift_ = 0;
  int busy_ = 0;
  int blink_time_ = 0;
  bool blink_phase_ = false; // the cursor's character is black
};

} // namespace vitrine::devices

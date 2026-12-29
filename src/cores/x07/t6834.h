// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (C) Sandro Ronco
//
// Derived from: MAME @ db241df3f0 src/mame/canon/x07.cpp (BSD-3-Clause), its T6834: the commands and their lengths.

// The T6834, the X-07's second processor: it has the display, the keyboard, the clock and the power, with 2K of RAM of
// its own. Its program was never dumped, so this does what its commands are described to do, and at once.

#pragma once

#include "cores/shared/calendar.h"
#include "cores/shared/matrix_keyboard.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::x07 {

constexpr int kLcdWidth = 120;
constexpr int kLcdHeight = 32;
constexpr std::size_t kFontSize = 2048;

class T6834 {
public:
  // What a byte for the main processor is.
  enum class Kind : std::uint8_t { Key = 0x00, Reply = 0x40, Event = 0x80 };

  T6834(std::span<const std::uint8_t> font, int clock_hz);

  // The batteries in.
  void power_on(const Calendar& now);
  // The main processor starts, after the reset button or with its power.
  void main_reset();
  // The memory was kept from another day: the machine starts as after Off.
  void woken_with(std::span<const std::uint8_t> memory);
  [[nodiscard]] std::span<const std::uint8_t> memory() const { return ram_; }

  void write(std::uint8_t value);
  [[nodiscard]] bool has_byte() const { return has_byte_; }
  [[nodiscard]] Kind kind() const { return kind_; }
  [[nodiscard]] std::uint8_t byte() const { return byte_; }
  void taken();

  // Often: counts the time, and looks at the keyboard a hundred times a second, when it returns true.
  bool run_to(std::int64_t now, const MatrixKeyboard& keyboard);
  // On/Break while the machine is on.
  void on_break() { event(kBreak); }

  // The main processor asked for its power to be cut, once.
  [[nodiscard]] bool take_power_off();
  // The buzzer sounds for a key.
  [[nodiscard]] bool clicks(std::int64_t now) const { return now < click_end_; }

  // The dots that are on, in `ink`. `stride` is in pixels.
  void draw(std::uint32_t* pixels, std::size_t stride, std::uint32_t ink) const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kOffPressed = 0x04;
  static constexpr std::uint8_t kBreak = 0x05;
  static constexpr std::size_t kRoom = 256;

  void event(std::uint8_t code);
  void offer();
  void execute();
  void reply(int value);
  [[nodiscard]] std::uint8_t next() { return in_[read_++ % kRoom]; }

  void read_time();
  void set_time();
  [[nodiscard]] std::uint8_t read_memory(int address) const;
  void write_memory(int address, std::uint8_t value);
  [[nodiscard]] std::uint8_t font_line(int offset) const;

  void dot(int x, int y, bool on);
  void clear_lines(int first, int count);
  void scroll();
  void line(int x, int y, int to_x, int to_y);
  void circle(int x, int y, int radius);
  void character(int column, int row, std::uint8_t code);
  void draw_function_keys();

  void reset_function_keys();
  void write_function_key(bool adds);
  void read_function_key();
  void write_start_program(bool adds);

  void key(std::size_t line, int bit);
  void queue(std::uint8_t character);

  const std::span<const std::uint8_t> font_;
  const int clock_hz_;
  std::vector<std::uint8_t> ram_ = std::vector<std::uint8_t>(0x800, 0);
  std::array<std::uint8_t, static_cast<std::size_t>(kLcdWidth) * kLcdHeight> dots_{};
  std::array<std::uint8_t, kRoom> in_{}; // the command that is coming
  std::array<std::uint8_t, kRoom> out_{};
  std::uint16_t written_ = 0; // of in_
  std::uint16_t read_ = 0;    // of in_
  std::uint16_t replies_ = 0; // in out_
  std::uint16_t replied_ = 0; // of them
  std::uint8_t keys_ = 0;     // characters that wait, in ram_
  std::uint8_t event_ = 0;

  bool has_byte_ = false;
  Kind kind_ = Kind::Key;
  std::uint8_t byte_ = 0;

  bool warm_ = false;  // the main memory has something from before
  bool sleep_ = false; // and goes on where it was
  bool power_off_ = false;
  bool lcd_on_ = true;
  bool keyboard_on_ = false;
  bool click_on_ = true;
  bool repeats_ = false;
  bool function_keys_shown_ = false;
  bool cursor_on_ = false;
  bool cursor_blink_ = false;
  std::uint8_t column_ = 0; // the cursor's
  std::uint8_t row_ = 0;
  std::uint8_t scroll_first_ = 0;
  std::uint8_t scroll_last_ = 3;

  Calendar clock_;
  std::array<std::uint8_t, 8> alarm_{};
  std::array<std::uint8_t, 10> lines_{}; // the keyboard's, as last seen
  std::uint8_t repeat_line_ = 0;
  std::uint8_t repeat_bit_ = 0;
  bool repeating_ = false;
  std::int64_t repeat_time_ = 0;
  std::int64_t now_ = 0;
  std::int64_t next_scan_ = 0;
  std::int64_t next_second_ = 0;
  std::int64_t next_blink_ = 0;
  std::int64_t click_end_ = 0;
};

} // namespace vitrine::cores::x07

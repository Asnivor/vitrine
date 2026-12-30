// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/machine/s2636.cpp (BSD-3-Clause, Vas Crabb), for the digits' shapes and
// the order of the objects' counters Modifications: written anew, dot by dot, with the data sheet's timing as the
// 2650's literature gives it.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::devices {

// Signetics' 2636 Programmable Video Interface with the 2621 that gives it the television's timing (PAL): four objects
// of 8 by 10 dots, each repeated down the screen as often as there is room, a grid of bars behind them, four digits,
// a tone, two analogue inputs and 37 bytes of memory. See README.md.
class S2636 {
public:
  static constexpr int kLineClocks = 227;
  static constexpr int kLines = 312;
  static constexpr int kFrameClocks = kLineClocks * kLines;
  static constexpr int kWidth = 184;            // the dots of a line between two horizontal resets
  static constexpr int kHeight = 269;           // and the lines between two vertical ones
  static constexpr std::uint8_t kVector = 0x03; // what it puts on the bus for an interrupt

  // The time starts with the vertical reset, when the picture is complete and a program has time to change it.
  void reset();

  // A clock, which is a dot. True when a line begins, with its horizontal reset over.
  bool tick();

  [[nodiscard]] std::uint8_t read(std::uint8_t address);
  [[nodiscard]] std::uint8_t peek(std::uint8_t address) const;
  void write(std::uint8_t address, std::uint8_t value);

  // The vertical reset, which the 2650 has at its SENSE input.
  [[nodiscard]] bool vertical_reset() const { return line_ >= kHeight; }
  [[nodiscard]] bool interrupt() const { return interrupt_; }
  std::uint8_t acknowledge() {
    interrupt_ = false;
    return kVector;
  }

  [[nodiscard]] bool sound() const { return level_; }
  [[nodiscard]] bool sound_off() const { return !sounding_; }

  // What the analogue inputs convert to by the end of the picture.
  void set_pot(std::size_t index, std::uint8_t value) { pots_[index] = value; }

  // The consoles' colour circuit turns the grid's and the screen's colours over unless the program tells it not to.
  // The dots of picture() have it done.
  void set_plain(bool plain) { plain_ = plain; }

  // Colours: bit 2 red, bit 1 green, bit 0 blue.
  [[nodiscard]] std::span<const std::uint8_t> picture() const { return picture_; }

  // All that a program can keep in it.
  [[nodiscard]] std::span<std::uint8_t> registers() { return registers_; }

  void sync_state(emu::StateArchive& archive, std::string_view name);

private:
  static constexpr std::size_t kObjects = 4;
  static constexpr std::size_t kDigits = 4;
  static constexpr int kRows = 10;

  struct Object {
    std::int32_t wait = 0; // lines before it shows
    std::int32_t row = 0;
    std::int32_t repeats = 0;      // of the row
    std::int32_t left = -1;        // the dot of this line that it begins at
    std::int32_t shown = 0;        // the row that this line shows
    std::int32_t complete_at = -1; // the dot of this line at which its last row is over
    bool showing = false;
    bool copy = false; // the first is over
  };

  void begin_line();
  void put_objects();
  void put_row(std::size_t index);
  void put_grid(int line);
  void put_digits(int line);
  void draw_dot(std::size_t dot);
  void complete(std::size_t index);
  void begin_vertical_reset();
  void clock_sound();
  [[nodiscard]] static constexpr std::size_t base_of(std::size_t object) { return object == 3 ? 0x40 : object * 0x10; }

  std::array<std::uint8_t, 0x100> registers_{};
  std::array<Object, kObjects> objects_{};
  std::array<std::uint8_t, kWidth> layers_{}; // of the line: the objects' bits, the grid's and the digits'
  std::array<std::uint8_t, static_cast<std::size_t>(kWidth) * kHeight> picture_{};
  std::array<std::uint8_t, 2> pots_{};
  std::int32_t line_ = kHeight;
  std::int32_t dot_ = 0;
  std::int32_t sound_count_ = 0;
  bool interrupt_ = false;
  bool level_ = false;
  bool sounding_ = false;
  bool plain_ = false;
};

} // namespace vitrine::devices

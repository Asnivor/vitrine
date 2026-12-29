// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Peter Trauner, David Viens (GPL-2.0-or-later)
// Derived from: MAME @ db241df3f0 src/mame/arcadia/arcadia_v.cpp, arcadia_a.cpp (the registers, the objects' places,
// the noise) Modifications: Copyright (C) 2026 Vitrine contributors. Written anew, dot by dot, with the sync
// generator's lines, the chip's hold on the processor and what the program can change when.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::devices {

// Signetics' 2637 Universal Video Interface with the 512 bytes of memory on its bus and the sync generator that drives
// it, the 2622 (NTSC) or the 2621 (PAL): 13 or 26 rows of 16 characters, four objects of 8 by 8 dots, a tone, noise and
// two pairs of analogue inputs. See README.md.
class S2637 {
public:
  static constexpr int kLineClocks = 227;
  static constexpr int kWidth = 188; // the dots of a line that a television shows
  static constexpr int kLeft = 30;   // where the characters begin among them
  static constexpr int kLoudest = 7; // of level()
  static constexpr std::size_t kInputs = 2;

  explicit S2637(bool pal) : lines_(pal ? 312 : 262), height_(pal ? 269 : 242) {}

  void reset();

  // A clock, which is a dot. True when a line begins.
  bool tick();

  // It has 768 addresses. 100h to 17Fh are for the parts that it selects: none of its own answers there.
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] static constexpr bool selects(std::uint16_t address) { return (address & 0x180) == 0x100; }

  // The vertical reset, which the 2650 has at its SENSE input.
  [[nodiscard]] bool vertical_reset() const { return line_ >= height_; }
  // It is fetching, and the processor stops before its next instruction.
  [[nodiscard]] bool holds_bus() const { return holding_; }

  [[nodiscard]] int level() const;

  // What the analogue inputs convert to by the end of the picture: a pair for each way that the program can choose.
  void set_pots(std::size_t way, std::uint8_t first, std::uint8_t second) { pots_[way] = {first, second}; }

  // The exclusive or gates behind it, which turn all colours over.
  void set_inverted(bool inverted) { inverted_ = inverted; }

  [[nodiscard]] int lines() const { return lines_; }
  [[nodiscard]] int height() const { return height_; }
  // Colours, the light the other way up: bit 2 no green, bit 1 no red, bit 0 no blue. So 0 is white and 7 black.
  [[nodiscard]] std::span<const std::uint8_t> picture() const {
    return std::span(picture_).first(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(height_));
  }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> registers() { return registers_; }

  void sync_state(emu::StateArchive& archive, std::string_view name);

private:
  static constexpr std::size_t kObjects = 4;
  static constexpr std::size_t kColumns = 16;
  static constexpr int kRowsOfAField = 13;
  static constexpr int kTallest = 269;

  void begin_line();
  void begin_picture();
  void fetch_row(int row);
  void put_characters(int line);
  void put_objects();
  void draw_dot(std::size_t dot);
  void clock_sound();
  [[nodiscard]] int row_height() const { return (shown_[1] & 0x80) != 0 ? 8 : 16; }
  [[nodiscard]] int rows() const { return (shown_[0] & 0x40) != 0 ? 2 * kRowsOfAField : kRowsOfAField; }

  const int lines_;
  const int height_;
  std::array<std::uint8_t, 0x200> ram_{};
  std::array<std::uint8_t, 0x80> registers_{}; // 180h to 1FFh
  std::array<std::uint8_t, 4> shown_{};        // the colours and sizes that this picture has
  std::array<std::uint8_t, 2 * kObjects> places_{};
  std::array<std::uint8_t, kColumns> row_{};
  std::array<std::uint8_t, kWidth> layers_{};  // of the line: the objects' bits and the characters'
  std::array<std::uint8_t, kWidth> colours_{}; // the characters' and the ground's
  std::array<std::uint8_t, static_cast<std::size_t>(kWidth) * kTallest> picture_{};
  std::array<std::array<std::uint8_t, kInputs>, 2> pots_{};
  std::array<std::uint8_t, kInputs> converted_{};
  std::int32_t line_ = 0;
  std::int32_t dot_ = 0;
  std::int32_t top_ = 1; // the characters' first line
  std::int32_t sound_count_ = 0;
  std::uint16_t noise_ = 0;
  std::uint8_t fetches_ = 0; // the number of the last fetch
  std::uint8_t shift_ = 0;   // of the row
  bool board_ = false;       // two grounds and two colours for characters
  bool holding_ = false;
  bool inverted_ = false;
  bool tone_ = false;
  bool crackle_ = false;
  bool sounding_ = false;
};

} // namespace vitrine::devices

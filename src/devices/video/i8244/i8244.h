// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Peter Trauner, Wilbert Pol, hap (BSD-3-Clause)
// Derived from: MAME @ db241df3f0 src/devices/video/i8244.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors. Written anew: spans of dots, and objects that go on until the
// chip has seen their end.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace vitrine::devices {

// Intel's 8244 (NTSC) and 8245 (PAL), the Odyssey 2's and Videopac's picture and sound: see README.md.
class I8244 {
public:
  enum class Kind : std::uint8_t { Ntsc, Pal };

  static constexpr int kWidth = 360; // dots of half a colour clock
  static constexpr int kHeight = 243;

  // Dots that were drawn, or passed in the blanking, all with the registers as they were.
  struct Span {
    int line;
    int from;
    int to;
  };

  explicit I8244(Kind kind);

  void reset();

  [[nodiscard]] int line_dots() const { return timing_.dots; }
  [[nodiscard]] int frame_lines() const { return timing_.lines; }

  // As many dots as asked for, or fewer: to the line's end at most.
  Span run(int dots);
  // The current line's dots: red 1, green 2, blue 4, bright 8.
  [[nodiscard]] std::span<const std::uint8_t> line() const { return row_; }
  // The CX input was low at a dot of the current line, after run() has drawn it: another picture chip's object.
  void external_object(int x);

  std::uint8_t read(std::uint8_t address);
  [[nodiscard]] std::uint8_t peek(std::uint8_t address) const;
  void write(std::uint8_t address, std::uint8_t value);

  [[nodiscard]] bool interrupt() const { return interrupt_; }
  [[nodiscard]] bool blanking() const { return vertical_blank() || horizontal_blank(); }
  // How loud the sound's output is, 0 to 15.
  [[nodiscard]] int sound() const {
    return sound_high_ && (registers_[kSound] & 0x80) != 0 ? registers_[kSound] & 15 : 0;
  }
  static constexpr int kLoudest = 15;

  [[nodiscard]] std::span<std::uint8_t> registers() { return registers_; }

  void sync_state(emu::StateArchive& archive, const std::string& name);

private:
  struct Timing {
    int dots;
    int lines;
    int vertical_blank_end;
    int horizontal_blank_end;
    int burst_gate;
  };
  // Characters: twelve alone, then four groups of four.
  static constexpr std::size_t kSingles = 12;
  static constexpr std::size_t kGroups = 4;
  static constexpr std::size_t kCharacters = kSingles + kGroups;
  static constexpr std::size_t kSprites = 4;
  static constexpr int kSpriteRows = 8;

  static constexpr std::uint8_t kControl = 0xA0;
  static constexpr std::uint8_t kStatus = 0xA1;
  static constexpr std::uint8_t kCollision = 0xA2;
  static constexpr std::uint8_t kColour = 0xA3;
  static constexpr std::uint8_t kBeamY = 0xA4;
  static constexpr std::uint8_t kBeamX = 0xA5;
  static constexpr std::uint8_t kShift = 0xA7;
  static constexpr std::uint8_t kSound = 0xAA;
  static constexpr std::size_t kHorizontalBars = 0xC0;
  static constexpr std::size_t kVerticalBars = 0xE0;

  [[nodiscard]] bool control(int bit) const { return (registers_[kControl] >> bit & 1) != 0; }
  [[nodiscard]] bool vertical_blank() const;
  [[nodiscard]] bool horizontal_blank() const;
  [[nodiscard]] int beam_x() const { return dot_ / 2; }
  [[nodiscard]] int beam_y() const;
  [[nodiscard]] std::uint8_t status() const;

  void begin_line();
  void end_line();
  void begin_blank();
  void clock_sound();

  void draw(int from, int to);
  void draw_grid(int from, int to);
  void draw_grid_part(int x, int width, std::uint8_t kind, int from, int to);
  void draw_characters(int from, int to);
  void draw_character(std::size_t at, int order, int x, int from, int to);
  void draw_sprite(std::size_t sprite, int from, int to);
  void find_neighbours(int from, int to);

  Timing timing_;
  Kind kind_;
  std::array<std::uint8_t, 0x100> registers_{};
  int dot_ = 0;
  int line_ = 0;

  // An object is on from the line of its Y until its end, which only an enabled display sees.
  std::array<bool, kCharacters> character_on_{};
  std::array<bool, kSprites> sprite_on_{};
  std::array<std::uint8_t, kSprites> sprite_line_{};

  std::array<std::uint8_t, kWidth> row_{};
  std::array<std::uint16_t, kWidth> objects_{};  // what is at each dot, as the collision register has it
  std::array<std::uint8_t, kWidth> character_{}; // the first character's order there, whose empty dots count too

  std::uint8_t events_ = 0; // the status register's bits that reading clears
  std::uint8_t collisions_ = 0;
  std::uint8_t held_x_ = 0;
  std::uint8_t held_y_ = 0;
  bool interrupt_ = false;

  std::uint8_t sound_prescaler_ = 0;
  std::uint8_t sound_shifts_ = 0;
  bool sound_due_ = false;
  bool sound_written_ = false;
  bool sound_high_ = false;
};

} // namespace vitrine::devices

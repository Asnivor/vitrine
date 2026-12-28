// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) Bryan McPhail, Ernesto Corvi, Andrew Prime, Zsolt Vasvari
// Copyright (c) 2022-2026 Rupert Carmichael
// Derived from: MAME @ db241df3f0 src/mame/snk/neogeo_spr.cpp, src/mame/snk/neogeo_v.cpp, src/mame/snk/neogeo.cpp
// Derived from: Geolith @ bb25aaaa35 src/geo_lspc.c
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::devices {

// SNK's video of the Neo Geo: the LSPC with its 68K of memory, the line buffers behind it and the colours. A picture is
// up to 380 columns of sixteen dots by up to 512, each shrunk as it likes, 96 of them on a line, and over them a layer
// of 40 x 32 characters that stays where it is. It counts the lines, and has the three interrupts.
//
// Time is in cycles of the 68000's clock, two for a dot; a line begins at the end of its synchronisation.
class SnkLspc {
public:
  static constexpr int kWidth = 320;
  static constexpr int kHeight = 224;
  static constexpr int kLineCycles = 768;
  static constexpr int kLines = 264;
  static constexpr int kFrameCycles = kLineCycles * kLines;
  static constexpr std::size_t kColors = 0x2000; // two banks

  // How a cartridge finds the characters beyond the first 4096.
  enum class FixBanks : std::uint8_t { None, Rows, Characters };

  SnkLspc();

  // The dots, which have to stay where they are: sixteen by sixteen of sprites in 128 bytes, eight by eight in 32.
  void set_graphics(std::span<const std::uint8_t> sprites, std::span<const std::uint8_t> characters, FixBanks banks);
  void power_on();
  void reset(); // the memories stay, and the beam goes on
  void run(int cycles);

  // The registers, by the word's number: 0 to 7.
  [[nodiscard]] std::uint16_t read(unsigned number) const;
  void write(unsigned number, std::uint16_t value);

  [[nodiscard]] std::uint16_t read_color(unsigned index) const { return colors_[bank_ | (index & 0xFFF)]; }
  void write_color(unsigned index, std::uint16_t value);
  void select_color_bank(bool second);
  void set_shadow(bool on);

  // For a machine without a layer for as long as it writes to its RAM, and the picture off: black all over.
  void set_layers(bool sprites, bool characters) {
    sprites_on_ = sprites;
    characters_on_ = characters;
  }
  void set_picture(bool on);

  // For a machine that keeps the interrupts itself: what has come since the last call.
  enum Interrupt : std::uint8_t { kPowerOn = 0x01, kTimer = 0x02, kVblank = 0x04 };
  [[nodiscard]] std::uint8_t take_interrupts() { return std::exchange(interrupts_, std::uint8_t{0}); }

  // The level that it asks the 68000 for, or 0.
  [[nodiscard]] int interrupt_level() const;

  [[nodiscard]] int line() const { return line_; }
  [[nodiscard]] std::span<const std::uint32_t> pixels() const { return pixels_; }
  [[nodiscard]] std::span<std::uint16_t> memory() { return memory_; }
  [[nodiscard]] std::span<std::uint16_t> colors() { return colors_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum TimerControl : std::uint8_t {
    kTimerInterrupts = 0x10,
    kLoadOnWrite = 0x20,
    kLoadAtVblank = 0x40,
    kLoadAtEnd = 0x80,
  };
  struct Point {
    int cycle;
    void (SnkLspc::*happens)();
  };
  static const std::array<Point, 5> kPoints;

  void to_vblank();
  void begin_picture_line();
  void to_sprites();
  void end_picture_line();
  void count_line();
  void load_timer();
  void set_next();
  void timer_ends();
  void draw_until_now();
  void draw_sprites(int line);
  void draw_sprite(unsigned sprite, unsigned row, unsigned height, unsigned left, unsigned shrink);
  void draw_characters();
  [[nodiscard]] unsigned character_bank(unsigned column, unsigned row) const;
  void step_animation();
  void set_mode(std::uint16_t value);
  [[nodiscard]] std::uint32_t shown(std::uint16_t color) const;
  void show_all_colors();

  std::span<const std::uint8_t> sprites_;
  std::span<const std::uint8_t> characters_;
  FixBanks fix_banks_ = FixBanks::None;
  std::uint32_t sprite_mask_ = 0;
  std::uint32_t character_mask_ = 0;

  std::vector<std::uint16_t> memory_;
  std::vector<std::uint16_t> colors_;
  std::vector<std::uint32_t> shown_; // what colors_ look like
  std::vector<std::uint32_t> pixels_;
  // Two lines ahead, as the numbers of their colours; nought where there is nothing.
  std::array<std::array<std::uint16_t, kWidth>, 2> buffers_{};
  std::array<std::uint16_t, kWidth> dots_{}; // the line that is on its way out

  std::int64_t time_ = 0;
  std::int64_t line_time_ = 0; // when this line began
  std::int64_t next_ = 0;
  std::int64_t timer_end_ = 0;
  std::uint32_t timer_value_ = 0;
  std::uint32_t point_ = 0;
  std::int32_t line_ = 0;
  std::int32_t counted_ = 0; // the line as the register says it, which is ahead at a line's end
  std::int32_t drawn_ = 0;   // dots of this line
  std::uint16_t address_ = 0;
  std::uint16_t step_ = 0;
  std::uint16_t bank_ = 0;
  std::uint8_t timer_control_ = 0;
  std::uint8_t interrupts_ = 0;
  std::uint8_t animation_speed_ = 0;
  std::uint8_t animation_left_ = 0;
  std::uint8_t animation_ = 0;
  bool animation_off_ = false;
  bool shadow_ = false;
  bool sprites_on_ = true;
  bool characters_on_ = true;
  bool picture_on_ = true;
};

} // namespace vitrine::devices

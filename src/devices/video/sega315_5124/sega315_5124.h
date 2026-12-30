// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/video/315_5124.cpp, 315_5124.h (the line's events, the address masks, the
// levels of the colours, the leftmost pixels), copyright-holders Wilbert Pol, Enik Land

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Sega's video chips of the Mark III and the Master System: the 315-5124 and its successor of the Master System II, the
// 315-5246. They have the TMS9918A's modes, and a fourth of their own with 32 colours, scrolling and a line interrupt.
// The Game Gear's 315-5377 is the second one with 4096 colours to choose from, and an LCD on which only the middle of
// the picture shows; with a Master System cartridge in it takes that console's colours.
//
// Time is the chip's dot (its crystal over two), counted from the start. A line has 342 of them and begins with its
// sync; the picture's 256 are at kPictureDot. The chip is lazy: every access brings it up to its dot first, and the
// machine calls run_to() at next_event(), where the interrupt line can change. What it shows is fetched as the beam
// comes to each column, so a change in the middle of a line shows where it was made; the horizontal scroll and the
// display's switch are latched at the line's start, the vertical scroll at the frame's.
class Sega315Vdp {
public:
  enum class Model : std::uint8_t { Sega315_5124, Sega315_5246, Sega315_5377 };

  static constexpr int kLineDots = 342;
  static constexpr int kBorderDot = 50; // where the visible part of a line begins
  static constexpr int kLeftBorder = 13;
  static constexpr int kPictureDot = kBorderDot + kLeftBorder;
  static constexpr int kPictureWidth = 256;
  static constexpr int kRightBorder = 15;
  static constexpr int kVisibleWidth = kLeftBorder + kPictureWidth + kRightBorder;
  static constexpr int kFirstVisibleLine = 16; // after the sync and the blanking
  static constexpr std::size_t kVramSize = 0x4000;
  static constexpr std::size_t kColours = 32;
  // What the Game Gear's screen shows, from the middle of the picture.
  static constexpr int kGearWidth = 160;
  static constexpr int kGearHeight = 144;

  Sega315Vdp(Model model, bool pal);
  // The Game Gear's chip: whether it takes the Master System's colours, as a pin of the cartridge tells it.
  void set_master_system(bool on);

  [[nodiscard]] int lines() const { return pal_ ? 313 : 262; }
  [[nodiscard]] int visible_lines() const { return pal_ ? 294 : 243; }
  // The picture's height and the line on which it begins.
  [[nodiscard]] int picture_lines() const { return picture_lines_; }
  [[nodiscard]] int picture_start() const;

  void power_on();
  void reset();

  // ---- the ports ----
  void write_data(std::uint8_t value, std::int64_t dot);
  void write_control(std::uint8_t value, std::int64_t dot);
  [[nodiscard]] std::uint8_t read_data(std::int64_t dot);
  [[nodiscard]] std::uint8_t read_status(std::int64_t dot);
  [[nodiscard]] std::uint8_t read_line_counter(std::int64_t dot);
  // The horizontal counter stands still until a controller port's TH pin rises.
  [[nodiscard]] std::uint8_t read_dot_counter() const { return latched_dot_counter_; }
  void latch_dot_counter(std::int64_t dot);

  // ---- time ----
  void run_to(std::int64_t dot);
  [[nodiscard]] std::int64_t next_event() const;
  [[nodiscard]] bool interrupt() const {
    return ((status_ & kFrameFlag) != 0 && (registers_[1] & 0x20) != 0) || (line_flag_ && (registers_[0] & 0x10) != 0);
  }
  [[nodiscard]] int line() const { return line_; }
  // The dot at which the present line began.
  [[nodiscard]] std::int64_t line_start() const { return at_ - dot_; }
  // The pulses of the composite sync, which a counter in the Japanese Master System goes by.
  [[nodiscard]] std::uint32_t sync_pulses() const { return sync_pulses_; }

  // ---- the picture: kVisibleWidth by visible_lines(), 0xAARRGGBB ----
  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }

  // ---- for debuggers and tests ----
  [[nodiscard]] std::span<std::uint8_t> vram() { return vram_; }
  [[nodiscard]] std::span<std::uint8_t> colours() {
    return std::span(colours_).first(model_ == Model::Sega315_5377 ? 2 * kColours : kColours);
  }
  [[nodiscard]] std::uint8_t reg(std::size_t number) const { return registers_[number & 0x0F]; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kFrameFlag = 0x80;
  static constexpr std::uint8_t kOverflowFlag = 0x40;
  static constexpr std::uint8_t kCollisionFlag = 0x20;
  static constexpr std::uint8_t kFlags = kFrameFlag | kOverflowFlag | kCollisionFlag;
  static constexpr int kNone = -1;

  // The modes of the TMS9918A, and Sega's own.
  enum class Mode : std::uint8_t { Graphics1, Text, Graphics2, Multicolour, Sega };

  // What happens in a line, at which dot.
  struct Timing {
    int scroll = 22;
    int counter = 23;
    int flag = 24;
    int blank = 25;
    int line_flag = 26;
    int collision = 59; // for the leftmost column
  };
  static constexpr Timing kGearTiming = {25, 28, 26, 25, 27, 62};

  [[nodiscard]] bool old_chip() const { return model_ == Model::Sega315_5124; }
  [[nodiscard]] std::uint8_t at(int address) const { return vram_[static_cast<std::size_t>(address) % kVramSize]; }
  void set_register(std::size_t number, std::uint8_t value);
  void choose_mode();

  void begin_line();
  void count_line(int line);
  void line_events();
  [[nodiscard]] int next_dot() const;

  // ---- drawing ----
  void draw(int from, int to);
  [[nodiscard]] std::uint32_t backdrop() const;
  [[nodiscard]] std::uint32_t tms_colour(std::uint8_t pen) const;
  [[nodiscard]] std::uint32_t dot_colour(int x);
  void fetch_sega_column(int column);
  void fetch_tms_column(int column);
  [[nodiscard]] std::uint8_t leftmost_pen() const;
  struct Tile {
    int number = 0;
    int row = 0; // of its eight
    bool mirrored = false;
    bool over = false;        // the sprites
    std::uint8_t colours = 0; // the first of its sixteen
  };
  [[nodiscard]] Tile sega_tile(int column) const;
  void find_sprites(int line);
  void find_sega_sprites(int line);
  void find_tms_sprites(int line);
  void overflow(int line, int number);
  void lay_dot(int x, std::uint8_t pen);
  void write_colour(std::uint8_t value);
  void find_colours();

  Model model_;
  bool pal_;
  Timing timing_;
  bool wide_colours_ = false;                   // twelve bits each, in two bytes
  std::array<std::uint32_t, 64> levels_{};      // each colour that the chip can show
  std::array<std::uint32_t, 16> tms_colours_{}; // those of the old modes

  std::array<std::uint8_t, kVramSize> vram_{};
  std::array<std::uint8_t, 2 * kColours> colours_{};
  std::array<std::uint32_t, kColours> shown_colours_{}; // from colours_
  std::array<std::uint8_t, 16> registers_{};
  std::uint16_t address_ = 0;
  std::uint8_t access_ = 0; // the upper two bits of the last command
  bool second_ = false;     // the next command byte is a second one
  std::uint8_t buffer_ = 0;
  std::uint8_t status_ = 0;
  bool line_flag_ = false;

  Mode mode_ = Mode::Graphics1;
  int picture_lines_ = 192;

  // ---- the beam ----
  std::int64_t at_ = 0;
  int line_ = 0; // from the vertical sync
  int dot_ = 0;
  std::uint32_t sync_pulses_ = 0;
  std::uint8_t line_counter_ = 0;
  std::uint8_t latched_dot_counter_ = 0;
  std::uint8_t scroll_x_ = 0;
  std::uint8_t scroll_y_ = 0;
  bool blank_ = true;
  // What is due later in the line.
  bool frame_flag_due_ = false;
  bool line_flag_due_ = false;
  bool overflow_due_ = false;
  std::uint8_t overflow_number_ = 0;
  int collision_x_ = kNone;

  // ---- the line being drawn ----
  int column_ = kNone;
  std::array<std::uint8_t, 8> column_pens_{};
  bool column_over_ = false;
  // The sprites: a pen for each dot, and kNoPen where there is none.
  static constexpr std::uint8_t kNoPen = 0xFF;
  std::array<std::uint8_t, kPictureWidth> sprite_pens_{};

  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::devices

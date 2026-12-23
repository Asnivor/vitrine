// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::agat {

inline constexpr int kLineDots = 672; // of 10.5 MHz
inline constexpr int kLines = 312;
inline constexpr int kPictureLines = 256;

// The Agat's display controller, which shows a page of the memory in one of eight ways that a program chooses by the
// address it touches. The Agat-9's has four palettes, twice the colours in its finer mode, and an Apple II's text and
// graphics besides.
class Video {
public:
  enum class Kind : std::uint8_t { Agat7, Agat9 };

  // What a television shows: a little border round the picture, always black.
  static constexpr int kFirstDot = 40; // counted, as the line's dots are, from the end of its sync
  static constexpr int kWidth = 592;
  static constexpr int kTopBorder = 16;
  static constexpr int kHeight = kPictureLines + 2 * kTopBorder;

  // `ram` is the machine's memory from its first byte, a power of two long; `font` has 256 characters of eight lines.
  Video(Kind kind, std::span<const std::uint8_t> ram, std::span<const std::uint8_t> font);

  void power_on();
  void start_frame() { next_line_ = 0; }
  void end_frame();
  // Draws what the beam has passed by `dot` of `line`. Call it before anything the picture is made from changes.
  void draw_until(int line, int dot);

  void choose(std::uint8_t mode); // an address &C7mm
  [[nodiscard]] std::uint8_t mode() const { return mode_; }
  void choose_apple(int port); // &C050 to &C057, and the palette at &C058 to &C05B

  [[nodiscard]] std::span<const std::uint32_t> pixels() const { return pixels_; }
  void sync_state(emu::StateArchive& archive);

private:
  using Line = std::array<std::uint8_t, kWidth>; // the dots' colours

  void draw_line(int line, int first, int last);
  void draw_agat(int line);
  void draw_apple(int line);
  void draw_apple_text(int line, std::size_t row);
  void draw_apple_graphics(std::size_t row);
  void draw_text(int line);
  void draw_two_colours(int line);
  void draw_four_colours(int line);
  void draw_sixteen_colours(int line);
  void put(int& at, int dots, std::uint8_t colour);
  [[nodiscard]] std::uint8_t byte(std::size_t address) const { return ram_[address & (ram_.size() - 1)]; }
  [[nodiscard]] int glyph_width() const { return kind_ == Kind::Agat9 ? 7 : 8; }

  const Kind kind_;
  std::span<const std::uint8_t> ram_;
  std::span<const std::uint8_t> font_;
  std::vector<std::uint32_t> pixels_;
  Line dots_{};
  int next_line_ = 0; // being drawn
  int next_dot_ = 0;  // of the picture's width

  std::uint8_t mode_ = 0;
  std::uint8_t palette_ = 0;
  bool apple_ = false; // the picture is an Apple's
  bool apple_graphics_ = false;
  bool apple_mixed_ = false;
  bool apple_second_page_ = false;
  std::uint32_t frames_ = 0; // for the flashing
};

} // namespace vitrine::cores::agat

// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Nathan Woods, R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple3_m.cpp, apple3_v.cpp and apple3.cpp (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/apple2/video.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::cores::apple3 {

// The picture: 40 columns of colour text or 80 of plain, whose characters are RAM; four graphics modes; and an Apple
// II's when one is emulated.
class Video {
public:
  static constexpr int kColumns = 40;
  static constexpr int kLines = 192;
  static constexpr std::size_t kFontSize = 0x400;

  // The switches at C050 to C057: an even address clears one, an odd one sets it.
  static constexpr std::uint8_t kColour = 0x01; // VM0; an Apple II's TEXT
  static constexpr std::uint8_t kWide = 0x02;   // VM1; its MIXED
  static constexpr std::uint8_t kPage2 = 0x04;
  static constexpr std::uint8_t kGraphics = 0x08; // VM3; its HIRES

  void power_on();
  void set_switch(int number, bool on);
  [[nodiscard]] std::uint8_t switches() const { return switches_; }
  void set_smooth_scroll(bool on) { smooth_scroll_ = on; }
  // One bit of how many lines the graphics are scrolled by.
  void set_scroll_bit(int bit, bool on);
  void set_font_loading(bool on) { font_loading_ = on; }

  // The end of the vertical blank: eight rows of characters go from the screen's unused bytes to the character RAM, if
  // that is on.
  void end_blank(std::span<const std::uint8_t> system);
  // One cell of seven or fourteen dots, as the beam gets there. `ram` is all of it, whose last bank has the text.
  void cell(int line, int column, std::span<const std::uint8_t> ram, bool on, bool emulating, bool flash);

  void set_monitor(std::string_view name);
  void render();
  [[nodiscard]] emu::VideoView view() const;

  [[nodiscard]] std::span<std::uint8_t> font() { return font_; }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kCellDots = 14;
  static constexpr int kWidth = static_cast<int>(apple2::Video::kWidth);
  static constexpr int kHeight = static_cast<int>(apple2::Video::kHeight);
  static constexpr int kLeft = static_cast<int>(apple2::Video::kLeft);
  static constexpr int kTop = static_cast<int>(apple2::Video::kTop);
  static constexpr int kPictureWidth = kColumns * kCellDots;

  using Dots = std::span<std::uint8_t, kCellDots>;

  // A character's dots on a line of it, inverted or flashing as its codes say.
  [[nodiscard]] std::uint8_t glyph(std::uint8_t code, int line, bool flash) const;
  void text(Dots dots, int line, int column, std::span<const std::uint8_t> system, bool flash) const;
  void graphics(Dots dots, int line, int column, std::span<const std::uint8_t> ram) const;
  void apple2_cell(int line, int column, std::span<const std::uint8_t> ram, bool flash);

  std::uint8_t switches_ = 0;
  std::uint8_t scroll_ = 0;
  bool smooth_scroll_ = false;
  bool font_loading_ = false;
  std::array<std::uint8_t, kFontSize> font_{};

  bool emulating_ = false; // the last picture was an Apple II's
  std::array<std::uint8_t, static_cast<std::size_t>(kPictureWidth) * kLines> dots_{};
  std::array<std::uint32_t, 16> colours_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kWidth) * kHeight> image_{};
  apple2::Video apple2_;
};

} // namespace vitrine::cores::apple3

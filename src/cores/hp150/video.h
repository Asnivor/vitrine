// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Pascal Gervaix, Curt Coder
// Derived from: MAME @ 9c3f2240e3 src/mame/hp/hp150.cpp (where the picture is and how a cell becomes dots) and
//               src/devices/video/crt9007.cpp (the controller's interrupts)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine, with what MAME
// leaves out from HP's Technical Reference Manual (45625-90001).

#pragma once

#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::hp150 {

// The picture: 27 rows of 80 characters, and 512x390 dots of graphics over them, a dot of which is as wide as one and
// a half of the characters'. An SMC CRT9007 fetches the characters through a table of row addresses, and HP's own chip
// draws them. The buffer has two columns to a character's dot, for the glyphs that are moved by half a dot.
class Video {
public:
  static constexpr int kDotHz = 25'771'500;
  static constexpr int kDotsPerLine = 1035;
  static constexpr int kLines = 415;
  static constexpr int kWidth = 1536;
  static constexpr int kHeight = 390;

  static constexpr std::size_t kTextBytes = 0x3000;
  static constexpr std::size_t kGraphicsBytes = 0x8000;
  static constexpr std::size_t kGlyphBytes = 0x4000;

  explicit Video(std::vector<std::uint8_t> glyphs)
      : glyphs_(std::move(glyphs)), picture_(kWidth * std::size_t{kHeight}) {}

  void power_on();

  // The bus from D0000: the characters' RAM, then the registers and the attribute latch.
  [[nodiscard]] std::uint8_t peek(std::uint32_t offset) const;
  std::uint8_t read(std::uint32_t offset);
  void write(std::uint32_t offset, std::uint8_t value);
  [[nodiscard]] std::span<std::uint8_t> text() { return text_; }
  [[nodiscard]] std::span<std::uint8_t> graphics() { return graphics_; }

  // One line of the frame, as the beam reaches it.
  void start_line(int line);
  [[nodiscard]] bool interrupt() const { return (status_ & kPending) != 0; }

  void set_ink(std::uint32_t full, std::uint32_t half) { inks_ = {0xFF000000, half, full}; }
  [[nodiscard]] emu::VideoView view() const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kPending = 0x80;

  [[nodiscard]] static constexpr bool is_register(std::uint32_t offset) { return offset >= 0x3000 && offset < 0x3080; }
  std::uint8_t read_register(unsigned number, bool look);
  void signal(std::uint8_t reason);
  void draw_line(int y);
  void draw_text(int row, int line, std::span<std::uint8_t, kWidth> graphics, std::uint32_t* out) const;

  std::vector<std::uint8_t> glyphs_;
  std::array<std::uint8_t, kTextBytes> text_{};
  std::array<std::uint8_t, kGraphicsBytes> graphics_{};
  std::array<std::uint8_t, 0x40> registers_{};
  std::uint8_t status_ = 0;
  std::uint8_t latch_ = 0;
  std::array<std::uint32_t, 3> inks_{0xFF000000, 0xFF37A64D, 0xFF56FF76}; // dark, half bright, bright
  std::vector<std::uint32_t> picture_;
};

} // namespace vitrine::cores::hp150

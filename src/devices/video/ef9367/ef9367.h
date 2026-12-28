// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Jean-Francois DEL NERO
// Derived from: MAME @ db241df3f0
//               src/devices/video/ef9365.cpp and ef9365.h (the registers, the line and character drawing)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Thomson's EF9367 graphic display processor: it draws lines and characters in a bitmap of its own, a dot for each of
// its clocks, in the time that showing the picture leaves. See README.md.
//
// Time is in its clocks (1.5 MHz where a line lasts 64 microseconds). Board is the machine's own type, and has
//   void gdp_plot(int x, int y, bool pen)    a dot, set by the pen or cleared by the eraser; y counts up
//   void gdp_fill(bool pen)                  the whole memory
//   void gdp_access(int x, int y)            the memory cycle for the machine's own use (command 0F)
class Ef9367 {
public:
  static constexpr std::size_t kFontBytes = 480; // 96 characters of 5 by 8 dots, in a row without gaps
  static constexpr int kClocksPerLine = 96;
  // The lines of a picture, and those of them that show: at 50 Hz, or at 60.
  struct Lines {
    int all;
    int shown;
  };
  static constexpr Lines k50Hz = {312, 256};
  static constexpr Lines k60Hz = {262, 208};

  // Without a font it leaves the characters out.
  explicit Ef9367(std::span<const std::uint8_t> font, Lines lines = k50Hz)
      : font_(font), blank_lines_(lines.all - lines.shown), clocks_per_frame_(kClocksPerLine * lines.all) {}

  void reset();
  // The FMAT input: 512 lines, interlaced, and not 256.
  void set_tall(bool on) { tall_ = on; }

  [[nodiscard]] std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  template <class Board>
  void write(int reg, std::uint8_t value, Board& board);

  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const;
  [[nodiscard]] bool interrupt() const { return pending_ != 0; }
  // The high-speed write mode shows nothing.
  [[nodiscard]] bool showing() const { return (control1_ & kHighSpeed) == 0; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kPenDown = 0x01, kPen = 0x02, kHighSpeed = 0x04, kCyclic = 0x08;
  static constexpr std::uint8_t kVertical = 0x08, kTilted = 0x04; // CTRL2
  static constexpr std::uint8_t kLightPen = 0x01, kBlanking = 0x02, kReady = 0x04, kOutside = 0x08;

  template <class Board>
  void command(std::uint8_t value, Board& board);
  template <class Board>
  void line(int dx, int dy, Board& board);
  template <class Board>
  void symbol(int character, int width, int height, Board& board);
  template <class Board>
  void dot(int x, int y, Board& board);
  void engage(std::int64_t clocks);
  void engage_frames(int frames);
  [[nodiscard]] int height() const { return tall_ ? 512 : 256; }
  [[nodiscard]] bool outside(int x, int y) const { return x < 0 || x >= 1024 || y < 0 || y >= height(); }
  [[nodiscard]] bool font_dot(int character, int x, int y) const;

  std::span<const std::uint8_t> font_;
  int blank_lines_;
  int clocks_per_frame_;
  std::uint8_t control1_ = 0;
  std::uint8_t control2_ = 0;
  std::uint8_t size_ = 0x11;
  std::uint8_t delta_x_ = 0;
  std::uint8_t delta_y_ = 0;
  std::uint16_t x_ = 0;
  std::uint16_t y_ = 0;
  std::uint8_t pending_ = 0; // the interrupts, as in the status register
  bool tall_ = false;
  bool blanking_ = true;
  bool busy_ = false;
  std::int64_t time_ = 0;
  std::int64_t ready_at_ = 0;
};

template <class Board>
void Ef9367::write(int reg, std::uint8_t value, Board& board) {
  switch (reg & 15) {
  case 0:
    command(value, board);
    break;
  case 1:
    control1_ = value & 0x7F;
    break;
  case 2:
    control2_ = value & 0x0F;
    break;
  case 3:
    size_ = value;
    break;
  case 5:
    delta_x_ = value;
    break;
  case 7:
    delta_y_ = value;
    break;
  case 8:
    x_ = static_cast<std::uint16_t>((x_ & 0xFF) | (value & 15) << 8);
    break;
  case 9:
    x_ = static_cast<std::uint16_t>((x_ & 0xF00) | value);
    break;
  case 10:
    y_ = static_cast<std::uint16_t>((y_ & 0xFF) | (value & 15) << 8);
    break;
  case 11:
    y_ = static_cast<std::uint16_t>((y_ & 0xF00) | value);
    break;
  default:
    break;
  }
}

template <class Board>
void Ef9367::dot(int x, int y, Board& board) {
  x &= 0xFFF;
  y &= 0xFFF;
  if ((control1_ & kPenDown) == 0 || (outside(x, y) && (control1_ & kCyclic) == 0)) {
    return;
  }
  board.gdp_plot(x & 1023, y & (height() - 1), (control1_ & kPen) != 0);
}

template <class Board>
void Ef9367::command(std::uint8_t value, Board& board) {
  constexpr int kStart = 4; // to notice the command and set itself up
  if (value >= 0x20 && value < 0x80) {
    symbol(value - 0x20, 5, 8, board);
    return;
  }
  if (value >= 0x10) { // a line: its lengths in the registers, or in the command
    const bool small = value >= 0x80;
    int dx = small ? value >> 5 & 3 : delta_x_;
    int dy = small ? value >> 3 & 3 : delta_y_;
    if (!small && (value & 0x08) != 0) { // the smaller is taken for the larger
      dx = dy = dx > dy ? dx : dy;
    }
    const int direction = value & 7;
    if ((direction & 1) == 0) { // along an axis
      const bool vertical = direction == 2 || direction == 4;
      (vertical ? dx : dy) = 0;
    }
    const bool left = direction == 3 || direction == 6 || direction == 7;
    const bool down = direction == 4 || direction == 5 || direction == 7;
    line(left ? -dx : dx, down ? -dy : dy, board);
    return;
  }
  const int frames = tall_ ? 2 : 1;
  switch (value) {
  case 0x0:
    control1_ |= kPen;
    break;
  case 0x1:
    control1_ &= static_cast<std::uint8_t>(~kPen);
    break;
  case 0x2:
    control1_ |= kPenDown;
    break;
  case 0x3:
    control1_ &= static_cast<std::uint8_t>(~kPenDown);
    break;
  case 0x7:
    size_ = 0x11;
    control1_ = control2_ = delta_x_ = delta_y_ = 0;
    [[fallthrough]];
  case 0x6:
    x_ = y_ = 0;
    [[fallthrough]];
  case 0x4:
    board.gdp_fill(false);
    engage_frames(frames);
    return;
  case 0x5:
    x_ = y_ = 0;
    break;
  case 0xA:
    symbol(-1, 5, 8, board);
    return;
  case 0xB:
    symbol(-1, 4, 4, board);
    return;
  case 0xC:
    board.gdp_fill((control1_ & kPen) != 0);
    engage_frames(frames);
    return;
  case 0xD:
    x_ = 0;
    break;
  case 0xE:
    y_ = 0;
    break;
  case 0xF:
    board.gdp_access(x_ & 1023, y_ & (height() - 1));
    break;
  default:
    break; // the light pen's two: there is none
  }
  engage(kStart);
}

// Bresenham's, with the origin and the end both drawn, and the pen up in the gaps of the line's type.
template <class Board>
void Ef9367::line(int dx, int dy, Board& board) {
  // dots on and off by turns
  static constexpr std::array<std::array<int, 4>, 4> kTypes = {
      {{1, 0, 1, 0}, {2, 2, 2, 2}, {4, 4, 4, 4}, {10, 2, 2, 2}}};
  const auto& type = kTypes[control2_ & 3];
  const int across = dx < 0 ? -dx : dx;
  const int up = dy < 0 ? -dy : dy;
  const int length = across > up ? across : up;
  const int lesser = across > up ? up : across;
  const int step_x = dx < 0 ? -1 : 1;
  const int step_y = dy < 0 ? -1 : 1;
  int x = x_;
  int y = y_;
  int error = 2 * lesser - length;
  std::size_t part = 0;
  int left = type[0];
  for (int n = 0; n <= length; ++n) {
    while (left == 0) {
      part = (part + 1) & 3;
      left = type[part];
    }
    --left;
    if ((part & 1) == 0) {
      dot(x, y, board);
    }
    const bool both = error > 0;
    error += both ? 2 * (lesser - length) : 2 * lesser;
    x += across > up || both ? step_x : 0;
    y += across <= up || both ? step_y : 0;
  }
  x_ = static_cast<std::uint16_t>((x_ + dx) & 0xFFF);
  y_ = static_cast<std::uint16_t>((y_ + dy) & 0xFFF);
  constexpr int kSetUp = 5;
  engage(kSetUp + length);
}

// A character, or a block if it is negative, with each dot as large as CSIZE says. The 4 by 4 block leaves no gap.
template <class Board>
void Ef9367::symbol(int character, int width, int height, Board& board) {
  const int p = (size_ >> 4) != 0 ? size_ >> 4 : 16;
  const int q = (size_ & 15) != 0 ? size_ & 15 : 16;
  const bool vertical = (control2_ & kVertical) != 0;
  const bool tilted = (control2_ & kTilted) != 0;
  for (int v = 0; v < height * q; ++v) {
    for (int u = 0; u < width * p; ++u) {
      if (character >= 0 && !font_dot(character, u / p, height - 1 - v / q)) {
        continue;
      }
      const int along = tilted ? u + v : u;
      dot(vertical ? x_ - v : x_ + along, vertical ? y_ + along : y_ + v, board);
    }
  }
  const int advance = (height == 4 ? 4 : 6) * p;
  auto& pen = vertical ? y_ : x_;
  pen = static_cast<std::uint16_t>((pen + advance) & 0xFFF);
  engage(std::int64_t{advance} * height * q);
}

} // namespace vitrine::devices

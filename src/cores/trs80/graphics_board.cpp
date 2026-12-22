// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/trs80/graphics_board.h"

namespace vitrine::cores::trs80 {

// The manual says only that the options are cleared. The other registers are taken to be cleared with them.
void GraphicsBoard::reset() {
  options_ = 0;
  first_column_ = 0;
  first_line_ = 0;
  mixed_ = false;
}

void GraphicsBoard::power_on() {
  memory_.fill(0);
  x_ = 0;
  y_ = 0;
  reset();
}

std::uint8_t GraphicsBoard::read_port(int port) {
  if (port != 2) {
    return 0xFF;
  }
  const auto value = memory_[address()];
  step(kXHeldOnRead, kYHeldOnRead);
  return value;
}

void GraphicsBoard::write_port(int port, std::uint8_t value) {
  switch (port) {
  case 0:
    x_ = value & 0x7F;
    break;
  case 1:
    y_ = value;
    break;
  case 2:
    memory_[address()] = value;
    step(kXHeldOnWrite, kYHeldOnWrite);
    break;
  case 3:
    options_ = value;
    break;
  case 0xC:
    first_column_ = value & 0x7F;
    break;
  case 0xD:
    first_line_ = value;
    break;
  case 0xE:
    mixed_ = (value & 1) != 0;
    break;
  default:
    break;
  }
}

void GraphicsBoard::step(std::uint8_t x_held, std::uint8_t y_held) {
  if ((options_ & x_held) == 0) {
    x_ = static_cast<std::uint8_t>(((options_ & kXDown) != 0 ? x_ - 1 : x_ + 1) & 0x7F);
  }
  if ((options_ & y_held) == 0) {
    y_ = static_cast<std::uint8_t>((options_ & kYDown) != 0 ? y_ - 1 : y_ + 1);
  }
}

void GraphicsBoard::render(int columns, int lines, bool wide_text, std::uint32_t* screen) const {
  const int width = columns * 8;
  // From the last dot back, so that a shorter line of text is read before it is drawn over.
  for (int line = lines - 1; line >= 0; --line) {
    const auto row = static_cast<std::size_t>((line + first_line_) & 0xFF) * kBytesPerLine;
    for (int x = width - 1; x >= 0; --x) {
      const auto byte = memory_[row + static_cast<std::size_t>((x / 8 + first_column_) & 0x7F)];
      bool lit = (byte & (0x80 >> (x & 7))) != 0;
      if (mixed_) {
        const int text = wide_text ? line * (width / 2) + x / 2 : line * width + x;
        lit = lit != ((screen[text] & 0x00FFFFFF) != 0);
      }
      screen[line * width + x] = lit ? 0xFFFFFFFFu : 0u;
    }
  }
}

void GraphicsBoard::sync_state(emu::StateArchive& ar) {
  ar.section("graphics_board", 1, [&] {
    ar.sync("x", x_);
    ar.sync("y", y_);
    ar.sync("options", options_);
    ar.sync("first_column", first_column_);
    ar.sync("first_line", first_line_);
    ar.sync("mixed", mixed_);
    ar.sync_array("memory", std::span(memory_));
  });
}

} // namespace vitrine::cores::trs80

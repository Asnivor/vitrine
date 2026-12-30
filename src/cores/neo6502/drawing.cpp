// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/{gfxcommands,efla,ellipse}.cpp

#include "cores/neo6502/data_tables.h"
#include "cores/neo6502/display.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace vitrine::neo6502 {

// While sprites are in use their nibble stays as it is.
void Display::mix(int offset, int keep) {
  if (offset >= 0 && offset < kWidth * kHeight) {
    std::uint8_t& pixel = memory_.picture[static_cast<std::size_t>(offset)];
    pixel = static_cast<std::uint8_t>((pixel & keep) ^ paint_.flip);
  }
}

void Display::plot_unchecked(int x, int y) { mix(x + y * kWidth, sprites_in_use() ? paint_.keep | 0xF0 : paint_.keep); }

void Display::plot(int x, int y) {
  if (on_screen(x, y)) {
    plot_unchecked(x, y);
  }
}

void Display::rectangle(int x1, int y1, int x2, int y2, bool solid, bool black) {
  if (x1 > x2) {
    std::swap(x1, x2);
  }
  if (y1 > y2) {
    std::swap(y1, y2);
  }
  const int left = std::max(0, x1);
  const int right = std::min(kWidth - 1, x2);
  int top = std::max(0, y1);
  int bottom = std::min(kHeight - 1, y2);
  if (right < left || bottom < top) {
    return;
  }
  const Paint before = paint_;
  if (black) {
    paint_.keep = 0;
    paint_.flip = 0;
  }
  const int keep = sprites_in_use() ? paint_.keep | 0xF0 : paint_.keep;
  const auto across = [&](int y) {
    for (int x = left; x <= right; ++x) {
      mix(x + y * kWidth, keep);
    }
  };
  const auto down = [&](int x) {
    for (int y = top; y <= bottom; ++y) {
      mix(x + y * kWidth, keep);
    }
  };
  if (solid) {
    for (int y = top; y <= bottom; ++y) {
      across(y);
    }
  } else {
    // Each pixel once, as it may be exclusive-ored.
    if (top == y1) {
      across(top++);
    }
    if (bottom == y2 && bottom != y1) {
      across(bottom--);
    }
    if (left == x1) {
      down(left);
    }
    if (right == x2) {
      down(right);
    }
  }
  paint_ = before;
}

// Po-Han Lin's line: the last pixel isn't drawn, and nothing is where either end is off the screen.
void Display::line(int x1, int y1, int x2, int y2) {
  if (!on_screen(x1, y1) || !on_screen(x2, y2)) {
    return;
  }
  int shorter = y2 - y1;
  int longer = x2 - x1;
  const bool steep = std::abs(shorter) > std::abs(longer);
  if (steep) {
    std::swap(shorter, longer);
  }
  const int step = longer < 0 ? -1 : 1;
  const double slope =
      longer == 0 ? static_cast<double>(shorter) : static_cast<double>(shorter) / static_cast<double>(std::abs(longer));
  double across = 0;
  for (int i = 0; i != longer; i += step) {
    if (steep) {
      plot_unchecked(x1 + static_cast<int>(across), y1 + i);
    } else {
      plot_unchecked(x1 + i, y1 + static_cast<int>(across));
    }
    across += slope;
  }
}

void Display::symmetry(int xs, int ys, int x, int y) {
  if (paint_.solid != 0) {
    line(xs - x, ys + y, xs + x, ys + y);
    line(xs - x, ys - y, xs + x, ys - y);
  } else {
    plot(xs + x, ys + y);
    plot(xs + x, ys - y);
    plot(xs - x, ys + y);
    plot(xs - x, ys - y);
  }
}

void Display::ellipse(int x1, int y1, int x2, int y2) {
  const int xc = (x1 + x2) / 2;
  const int yc = (y1 + y2) / 2;
  const int rx = std::abs((x1 - x2) / 2);
  const int ry = std::abs((y1 - y2) / 2);
  // The firmware's whole numbers have 32 bits, and so wrap for ellipses far larger than the screen.
  const auto times = [](auto... factors) {
    return static_cast<std::int32_t>((std::uint32_t{1} * ... * static_cast<std::uint32_t>(factors)));
  };
  const auto whole = [](std::int32_t value) { return static_cast<float>(value); };
  const std::int32_t rx2 = times(rx, rx);
  const std::int32_t ry2 = times(ry, ry);
  const float step_x = whole(times(2, ry2));
  const float step_y = whole(times(2, rx2));
  int x = 0;
  int y = ry;
  float d1 = static_cast<float>(static_cast<double>(static_cast<std::int32_t>(
                                    static_cast<std::uint32_t>(ry2) - static_cast<std::uint32_t>(times(rx2, ry)))) +
                                0.25 * rx * rx);
  float dx = 0;
  float dy = step_y * whole(y);
  constexpr int kLimit = 70000; // where the numbers have wrapped, the firmware may never end
  for (int i = 0; dx < dy && i < kLimit; ++i) {
    symmetry(xc, yc, x, y);
    ++x;
    dx += step_x;
    if (d1 < 0) {
      d1 = d1 + dx + whole(ry2);
    } else {
      --y;
      dy -= step_y;
      d1 = d1 + dx - dy + whole(ry2);
    }
  }
  const double half = static_cast<double>(static_cast<float>(x)) + 0.5;
  const float below = whole(y) - 1;
  float d2 =
      static_cast<float>(static_cast<double>(ry2) * (half * half) + static_cast<double>(whole(rx2) * (below * below)) -
                         static_cast<double>(times(rx2, ry2)));
  while (y >= 0) {
    symmetry(xc, yc, x, y);
    --y;
    dy -= step_y;
    if (d2 > 0) {
      d2 = d2 + whole(rx2) - dy;
    } else {
      ++x;
      dx += step_x;
      d2 = d2 + dx - dy + whole(rx2);
    }
  }
}

void Display::text(int x, int y, std::string_view text) {
  const int size = paint_.size;
  for (const char letter : text) {
    const int code = static_cast<std::uint8_t>(letter);
    if ((code >= ' ' && code < 0x80) || code >= 0xC0) {
      for (int row = 0; row < 8; ++row) {
        int bits = code >= 0xC0 ? user_font_[static_cast<std::size_t>((code & 0x3F) * 8 + row)]
                                : kFont[static_cast<std::size_t>((code - ' ') * 8 + row)];
        const int top = y + row * size;
        for (int column = 0; column < 6; ++column, bits <<= 1) {
          const int left = x + column * size;
          if ((bits & 0x80) != 0) {
            rectangle(left, top, left + size - 1, top + size - 1, true);
          } else if (paint_.solid != 0) {
            rectangle(left, top, left + size - 1, top + size - 1, true, true);
          }
        }
      }
    }
    x += 6 * size;
  }
}

// The object memory starts with a mark and how many tiles, small sprites and large ones follow, from 256 on.
int Display::find_image(int type, int id) const {
  constexpr int kSmall = 16 * 16 / 2;
  constexpr int kLarge = 32 * 32 / 2;
  if (id >= memory_.object(type + 1)) {
    return -1;
  }
  switch (type) {
  case 0:
    return 256 + id * kSmall;
  case 1:
    return 256 + memory_.object(1) * kSmall + id * kSmall;
  default:
    return 256 + (memory_.object(1) + memory_.object(2)) * kSmall + id * kLarge;
  }
}

void Display::image(int x, int y, int id) {
  if (memory_.object(0) == 0) {
    return;
  }
  const int size = id >= 0xC0 ? 32 : 16;
  const int type = id >= 0xC0 ? 2 : id >= 0x80 ? 1 : 0;
  const int address = find_image(type, id >= 0x80 ? id & 0x3F : id);
  const int flip_x = (paint_.mirror & 1) != 0 ? size - 1 : 0;
  const int flip_y = (paint_.mirror & 2) != 0 ? size - 1 : 0;
  const int scale = paint_.size;
  for (int column = 0; column < size; ++column) {
    for (int row = 0; row < size; ++row) {
      const int pair = memory_.object(address + column / 2 + row * size / 2);
      const int colour = (column & 1) != 0 ? pair & 0x0F : pair >> 4;
      if (colour == 0 && paint_.solid == 0) {
        continue;
      }
      paint_.flip = static_cast<std::uint8_t>(colour);
      paint_.keep = 0;
      const int left = x + (column ^ flip_x) * scale;
      const int top = y + (row ^ flip_y) * scale;
      if (scale == 1) {
        plot_unchecked(left, top);
      } else {
        rectangle(left, top, left + scale - 1, top + scale - 1, true);
      }
    }
  }
}

} // namespace vitrine::neo6502

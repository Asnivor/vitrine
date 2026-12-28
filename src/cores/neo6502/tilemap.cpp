// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/tilemap.cpp

#include "cores/neo6502/display.h"

#include <algorithm>
#include <cstdlib>

namespace vitrine::neo6502 {

namespace {

constexpr int kTileBytes = 16 * 16 / 2;

} // namespace

// The map: a mark, its width and height in tiles, then the tiles by rows.
void Display::set_tilemap(int address, int x, int y) {
  map_ = address;
  map_x_ = static_cast<std::int16_t>(x);
  map_y_ = static_cast<std::int16_t>(y);
  map_width_ = memory_.read(address + 1);
  map_height_ = memory_.read(address + 2);
}

void Display::put_tile_pixel(int& at, int colour) {
  if (at >= 0 && at < kWidth * kHeight) {
    std::uint8_t& pixel = memory_.picture[static_cast<std::size_t>(at)];
    pixel = static_cast<std::uint8_t>((pixel & 0xF0) | colour);
  }
  ++at;
}

// A tile's row from its left, `count` pixels of it. Tiles past the last one are solid (0xF1 to 0xFF) or leave the
// picture as it is. Large tiles show each pixel twice, and an odd count of them loses or gains a pixel, as on the
// board.
void Display::draw_tile_row(int& at, int tile, int row, int count, int size) {
  if (tile >= memory_.object(1)) {
    if (tile > 0xF0) {
      while (count-- > 0) {
        put_tile_pixel(at, tile & 0x0F);
      }
    } else {
      at += count;
    }
    return;
  }
  const int wide = size == 32 ? 2 : 1;
  int from = 256 + tile * kTileBytes + row * 8;
  const auto put = [&](int colour) {
    for (int i = 0; i < wide; ++i) {
      put_tile_pixel(at, colour);
    }
  };
  for (int pairs = count / 2 / wide; pairs > 0; --pairs) {
    const int pair = memory_.object(from++);
    put(pair >> 4);
    put(pair & 0x0F);
  }
  if ((count & 1) != 0) {
    put(memory_.object(from) >> 4);
  }
}

// The last `count` pixels of a tile's row, for the one that the window's left edge cuts.
void Display::draw_tile_end(int& at, int tile, int row, int count, int size) {
  if (tile >= memory_.object(1)) {
    draw_tile_row(at, tile, row, count, size);
    return;
  }
  const int wide = size == 32 ? 2 : 1;
  count /= wide;
  int from = 256 + tile * kTileBytes + row * 8 + (16 - count) / 2;
  const auto put = [&](int colour) {
    for (int i = 0; i < wide; ++i) {
      put_tile_pixel(at, colour);
    }
  };
  if ((count & 1) != 0) {
    put(memory_.object(from++) & 0x0F);
  }
  for (int pairs = count / 2; pairs > 0; --pairs) {
    const int pair = memory_.object(from++);
    put(pair >> 4);
    put(pair & 0x0F);
  }
}

std::uint8_t Display::draw_tilemap(int x1, int y1, int x2, int y2) {
  const int size = paint_.size == 2 ? 32 : 16;
  int from_x = map_x_;
  int from_y = map_y_;
  if (map_ < 0 || from_x < 0 || from_y < 0 || from_x >= map_width_ * size || from_y >= map_height_ * size) {
    return 1;
  }
  int left = std::min(x1, x2);
  int top = std::min(y1, y2);
  int width = static_cast<std::int16_t>(std::abs(x1 - x2));
  int height = static_cast<std::int16_t>(std::abs(y1 - y2));
  if (width < size) {
    return 1;
  }
  if (left < 0) {
    from_x -= left;
    width += left;
    left = 0;
  }
  if (top < 0) {
    from_y -= top;
    height += top;
    top = 0;
  }
  if (width <= 0 || height <= 0 || left >= kWidth || top >= kHeight) {
    return 0;
  }
  width = std::min(width, kWidth - left);
  height = std::min(height, kHeight - top);

  const int shown = std::clamp(map_width_ * size - from_x, 0, width);
  const int before = std::min(-from_x & (size - 1), shown); // up to the first whole tile
  const int tiles = (shown - before) / size;
  const int after = shown - before - tiles * size;
  int start = left + top * kWidth;
  for (int line = 0; line < height; ++line, start += kWidth) {
    const int y = from_y + line;
    int at = start;
    if (y >= map_height_ * size) {
      for (int i = 0; i < width; ++i) {
        put_tile_pixel(at, 0);
      }
      continue;
    }
    int tile = map_ + 3 + y / size * map_width_ + from_x / size;
    const int row = (size == 32 ? y / 2 : y) & 15;
    if (before != 0) {
      draw_tile_end(at, memory_.read(tile++), row, before, size);
    }
    for (int i = 0; i < tiles; ++i) {
      draw_tile_row(at, memory_.read(tile++), row, size, size);
    }
    if (after != 0) {
      draw_tile_row(at, memory_.read(tile++), row, after, size);
    }
    for (int i = shown; i < width; ++i) {
      put_tile_pixel(at, 0);
    }
  }
  return 0;
}

} // namespace vitrine::neo6502

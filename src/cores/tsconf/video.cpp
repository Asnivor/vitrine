// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/evo/tsconf_m.cpp (the modes, the layers and where the registers count from)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/tsconf/video.h"

#include <algorithm>

namespace vitrine::cores::tsconf {
namespace {

constexpr int kSpectrum = 0;
constexpr int kColours16 = 1;
constexpr int kColours256 = 2;
constexpr int kText = 3;

// VConfig
constexpr int kPlaneOver = 0x08;
constexpr int kNoObjects = 0x10;
constexpr int kNoPlane = 0x20;
// TSConfig, with plane 1's bits after plane 0's
constexpr int kShowTile0 = 0x04;
constexpr int kTiles0On = 0x20;
constexpr int kSpritesOn = 0x80;

constexpr int kSpriteCount = 85;
constexpr int kFlashFrames = 16;
constexpr std::size_t kPage = 0x4000;

// A colour's level goes from 0 to 24, which is where the board's converter ends; colours with bit 15 set use all of
// its five bits.
constexpr int level(int value, bool all) {
  constexpr int kTop = 24;
  return all ? value * 255 / 31 : std::min(value, kTop) * 255 / kTop;
}

} // namespace

Video::Video(const Registers& registers, std::span<const std::uint8_t> memory)
    : registers_(registers), memory_(memory), picture_(static_cast<std::size_t>(kWidth) * kHeight, 0xFF000000) {}

// The hardware starts with a palette of its own: every mix of four levels of each colour, then the Spectrum's sixteen
// colours twelve times over.
void Video::reset() {
  for (std::size_t index = 0; index < colours_.size(); ++index) {
    const int number = static_cast<int>(index);
    int red = 0;
    int green = 0;
    int blue = 0;
    if (number < 64) {
      blue = (number & 3) * 8;
      red = ((number >> 2) & 3) * 8;
      green = ((number >> 4) & 3) * 8;
    } else if ((number & 0x1F) == 8) {
      red = green = blue = 8;
    } else {
      const int bright = (number & 8) != 0 ? 24 : 16;
      blue = (number & 1) != 0 ? bright : 0;
      red = (number & 2) != 0 ? bright : 0;
      green = (number & 4) != 0 ? bright : 0;
    }
    const int colour = (red << 10) | (green << 5) | blue;
    palette_[index * 2] = static_cast<std::uint8_t>(colour);
    palette_[index * 2 + 1] = static_cast<std::uint8_t>(colour >> 8);
    set_colour(index);
  }
  latch();
}

void Video::set_colour(std::size_t index) {
  const int colour = palette_[index * 2] | (palette_[index * 2 + 1] << 8);
  const bool all = (colour & 0x8000) != 0;
  const int red = level((colour >> 10) & 31, all);
  const int green = level((colour >> 5) & 31, all);
  const int blue = level(colour & 31, all);
  colours_[index] = 0xFF000000u | static_cast<std::uint32_t>((red << 16) | (green << 8) | blue);
}

void Video::write_palette(std::size_t at, std::uint8_t value, int now) {
  run_until(now);
  at %= kPaletteBytes;
  palette_[at] = value;
  set_colour(at / 2);
}

void Video::latch() {
  static constexpr std::array<Area, 4> kAreas{
      {{52, 48, 256, 192}, {20, 44, 320, 200}, {20, 24, 320, 240}, {0, 0, 360, 288}}};
  const int config = registers_[kVConfig];
  area_ = kAreas[static_cast<std::size_t>(config >> 6)];
  mode_ = config & 3;
  page_mask_ = mode_ == kColours16 ? 0xF8 : mode_ == kColours256 ? 0xF0 : mode_ == kText ? 0xFE : 0xFF;
  first_page_ = registers_[kVPage] & page_mask_;
}

void Video::begin_line(int line, bool new_y) {
  latch();
  const int y = line - kBlankedLines - area_.top;
  if (y <= 0 || new_y) {
    row_ = pair(kGyLow);
  } else {
    row_ = (row_ + 1) & 0x1FF;
  }
  if (render_ && y >= 0 && y < area_.height) {
    compose_objects(y);
  }
}

// ---- tiles and sprites ----
// Each is drawn over what is there, from the back: sprites, tiles, sprites, tiles, sprites.
void Video::compose_objects(int y) {
  objects_.fill(0);
  const int config = registers_[kTsConfig];
  if ((registers_[kVConfig] & kNoObjects) != 0 || (config & 0xE0) == 0) {
    return;
  }
  const bool sprites = (config & kSpritesOn) != 0;
  int next = sprites ? draw_sprites(0, y) : 0;
  for (int plane = 0; plane < 2; ++plane) {
    if ((config & (kTiles0On << plane)) != 0) {
      draw_tiles(plane, y);
    }
    if (sprites) {
      next = draw_sprites(next, y);
    }
  }
}

// The patterns are a picture of 512x512 pixels, two to a byte; a tile's number is its place among 64x64.
void Video::draw_tiles(int plane, int y) {
  const int row = (pair(kTiles0Y + plane * 4) + y) & 0x1FF;
  int column = pair(kTiles0X + plane * 4);
  const std::size_t map = registers_[kTileMapPage] * kPage + static_cast<std::size_t>((row >> 3) * 256 + plane * 128);
  const std::size_t patterns = (registers_[static_cast<std::size_t>(kTiles0Page + plane)] & 0xF8u) * kPage;
  const int palette = ((registers_[kPalSel] >> (4 + plane * 2)) & 3) << 6;
  const bool show_zero = (registers_[kTsConfig] & (kShowTile0 << plane)) != 0;
  for (int x = -(column & 7); x < area_.width; x += 8, column = (column + 8) & 0x1FF) {
    const std::size_t entry = map + static_cast<std::size_t>((column >> 3) * 2);
    const int high = memory_[entry + 1];
    const int number = memory_[entry] | ((high & 0x0F) << 8);
    if (number == 0 && !show_zero) {
      continue;
    }
    const int line = (high & 0x80) != 0 ? 7 - (row & 7) : row & 7;
    const std::size_t pattern =
        patterns + static_cast<std::size_t>(((number >> 6) * 8 + line) * 256 + (number & 63) * 4);
    const int colours = palette | (high & 0x30);
    for (int pixel = std::max(0, -x); pixel < 8 && x + pixel < area_.width; ++pixel) {
      const int source = (high & 0x40) != 0 ? 7 - pixel : pixel;
      const int both = memory_[pattern + static_cast<std::size_t>(source >> 1)];
      const int colour = (source & 1) != 0 ? both & 0x0F : both >> 4;
      if (colour != 0) {
        objects_[static_cast<std::size_t>(x + pixel)] = static_cast<std::uint8_t>(colours | colour);
      }
    }
  }
}

int Video::draw_sprites(int from, int y) {
  const std::size_t patterns = (registers_[kSpritesPage] & 0xF8u) * kPage;
  for (int number = from; number < kSpriteCount; ++number) {
    const std::uint8_t* sprite = &sprites_[static_cast<std::size_t>(number) * 6];
    const bool last = (sprite[1] & 0x40) != 0;
    const int height = (((sprite[1] >> 1) & 7) + 1) * 8;
    int line = (y - (sprite[0] | ((sprite[1] & 1) << 8))) & 0x1FF;
    if ((sprite[1] & 0x20) != 0 && line < height) {
      const int width = (((sprite[3] >> 1) & 7) + 1) * 8;
      const int left = sprite[2] | ((sprite[3] & 1) << 8);
      const int tile = sprite[4] | ((sprite[5] & 0x0F) << 8);
      const int colours = sprite[5] & 0xF0;
      line = (sprite[1] & 0x80) != 0 ? height - 1 - line : line;
      const std::size_t row = patterns + static_cast<std::size_t>((((tile >> 6) * 8 + line) & 0x1FF) * 256);
      for (int pixel = 0; pixel < width; ++pixel) {
        const int x = (left + pixel) & 0x1FF;
        if (x >= area_.width) {
          continue;
        }
        const int source = ((tile & 63) * 8 + ((sprite[3] & 0x80) != 0 ? width - 1 - pixel : pixel)) & 0x1FF;
        const int both = memory_[row + static_cast<std::size_t>(source >> 1)];
        const int colour = (source & 1) != 0 ? both & 0x0F : both >> 4;
        if (colour != 0) {
          objects_[static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(colours | colour);
        }
      }
    }
    if (last) {
      return number + 1;
    }
  }
  return kSpriteCount;
}

// ---- the plane of graphics ----
void Video::draw_plane(int y, int from, int to) {
  const int palette = (registers_[kPalSel] & 0x0F) << 4;
  const std::size_t base = static_cast<std::size_t>(first_page_) * kPage;
  if (mode_ == kSpectrum) {
    const bool flashing = (frame_ / kFlashFrames & 1) != 0;
    const std::size_t line = base + static_cast<std::size_t>(((y & 7) << 8) | ((y & 0x38) << 2) | ((y & 0xC0) << 5));
    const std::size_t attributes = base + 0x1800 + static_cast<std::size_t>((y & 0xF8) << 2);
    for (int x = from; x < to; ++x) {
      const int column = (x >> 4) & 31;
      const int attribute = memory_[attributes + static_cast<std::size_t>(column)];
      const bool dot = ((memory_[line + static_cast<std::size_t>(column)] << ((x >> 1) & 7)) & 0x80) != 0;
      const bool ink = dot != (flashing && (attribute & 0x80) != 0);
      const int bright = (attribute >> 3) & 8;
      plane_[static_cast<std::size_t>(x)] =
          static_cast<std::uint8_t>(palette | bright | (ink ? attribute & 7 : (attribute >> 3) & 7));
    }
    return;
  }
  const int offset = pair(kGxLow);
  if (mode_ == kText) {
    const std::size_t line = registers_[kVPage] * kPage + static_cast<std::size_t>((row_ >> 3) * 256);
    const std::size_t font = (registers_[kVPage] ^ 1u) * kPage;
    for (int x = from; x < to; ++x) {
      const int at = offset + x;
      const std::size_t column = static_cast<std::size_t>((at >> 3) & 127);
      const int attribute = memory_[line + 128 + column];
      const int dots = memory_[font + memory_[line + column] * 8u + static_cast<std::size_t>(row_ & 7)];
      const bool ink = ((dots << (at & 7)) & 0x80) != 0;
      plane_[static_cast<std::size_t>(x)] =
          static_cast<std::uint8_t>(palette | (ink ? attribute & 15 : attribute >> 4));
    }
    return;
  }
  for (int x = from; x < to; ++x) {
    const std::size_t at = static_cast<std::size_t>((offset + (x >> 1)) & 0x1FF);
    if (mode_ == kColours256) {
      plane_[static_cast<std::size_t>(x)] = memory_[base + static_cast<std::size_t>(row_) * 512 + at];
    } else {
      const int both = memory_[base + static_cast<std::size_t>(row_) * 256 + at / 2];
      plane_[static_cast<std::size_t>(x)] =
          static_cast<std::uint8_t>(palette | ((at & 1) != 0 ? both & 15 : both >> 4));
    }
  }
}

// ---- the picture ----
void Video::run_until(int now) {
  if (now <= drawn_) {
    return;
  }
  if (render_) {
    int at = drawn_;
    while (at < now) {
      const int line = at / kLineClocks;
      const int end = std::min(now, (line + 1) * kLineClocks);
      const int y = line - kBlankedLines;
      if (y >= 0) {
        const int from = std::max((at - line * kLineClocks) / kPixelClocks - kBlankedPixels, 0);
        const int to = (end - line * kLineClocks) / kPixelClocks - kBlankedPixels;
        if (to > from) {
          draw(y, from, std::min(to, kWidth));
        }
      }
      at = end;
    }
  }
  drawn_ = now;
}

void Video::draw(int y, int from, int to) {
  std::uint32_t* out = &picture_[static_cast<std::size_t>(y) * kWidth];
  const std::uint32_t border = colours_[registers_[kBorder]];
  const int left = area_.left * 2;
  const int right = left + area_.width * 2;
  const int line = y - area_.top;
  if (line < 0 || line >= area_.height || from >= right || to <= left) {
    std::fill(out + from, out + to, border);
    return;
  }
  if (from < left) {
    std::fill(out + from, out + left, border);
    from = left;
  }
  if (to > right) {
    std::fill(out + right, out + to, border);
    to = right;
  }
  const int config = registers_[kVConfig];
  const bool plane = (config & kNoPlane) == 0;
  const bool over = (config & kPlaneOver) != 0;
  if (plane) {
    draw_plane(line, from - left, to - left);
  }
  const int clear = mode_ == kColours256 ? 0xFF : 0x0F;
  for (int x = from; x < to; ++x) {
    const std::size_t at = static_cast<std::size_t>(x - left);
    const int object = objects_[at / 2];
    const bool object_shows = object != 0 && !(plane && over && (plane_[at] & clear) != 0);
    out[x] = object_shows ? colours_[static_cast<std::size_t>(object)] : plane ? colours_[plane_[at]] : border;
  }
}

emu::VideoView Video::view() const {
  emu::VideoView view;
  view.pixels = picture_.data();
  view.width = kWidth;
  view.height = kHeight;
  view.pitch = kWidth;
  view.virtual_height = kHeight * 2;
  view.virtual_width = view.virtual_height * 4 / 3;
  return view;
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("palette", std::span(palette_));
    archive.sync_array("sprites", std::span(sprites_));
    archive.sync("row", row_);
    archive.sync("drawn", drawn_);
    archive.sync("frame", frame_);
  });
  for (std::size_t index = 0; index < colours_.size(); ++index) {
    set_colour(index);
  }
  latch();
}

} // namespace vitrine::cores::tsconf

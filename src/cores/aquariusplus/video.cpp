// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2024 Frank van den Hoef
// Derived from: aquarius-plus @ d6e72df81b System/emulator/fpga_cores/aqplus/AqpVideo.cpp and
//               System/fpga_cores/aqplus/src/video/*.v
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/aquariusplus/video.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::aquariusplus {
namespace {

constexpr std::uint8_t kTextOn = 0x01;
constexpr std::uint8_t kGraphicsMode = 0x06;
constexpr std::uint8_t kTileMap = 0x02;
constexpr std::uint8_t kBitmap = 0x04;
constexpr std::uint8_t kColourBitmap = 0x06;
constexpr std::uint8_t kSpritesOn = 0x08;
constexpr std::uint8_t kTextInFront = 0x10;
constexpr std::uint8_t kBorderFromEnd = 0x20;
constexpr std::uint8_t k80Columns = 0x40;
constexpr std::uint8_t kTextPage = 0x80;

constexpr std::uint8_t kBlankInterrupt = 0x01;
constexpr std::uint8_t kLineInterrupt = 0x02;

constexpr std::uint8_t kFlipX = 0x02; // the same in a tile map's entry and a sprite's attributes
constexpr std::uint8_t kFlipY = 0x04;
constexpr std::uint8_t kTall = 0x08;
constexpr std::uint8_t kPalette = 0x30;
constexpr std::uint8_t kPriority = 0x40;
constexpr std::uint8_t kSpriteOn = 0x80;

constexpr std::uint8_t kBitmapPalette = 0x10;
constexpr int kBlankLine = 480;

// The line as registers EC and ED have it: two of the beam's to one, and 255 for all after the 511th.
int counted(int line) { return line >= 512 ? 255 : line / 2; }

} // namespace

Video::Video() { power_on(); }

void Video::power_on() {
  text_.fill(0);
  characters_.fill(0);
  vram_.fill(0);
  palette_.fill(0);
  sprites_.fill({});
  for (std::size_t index = 0; index < palette_.size(); ++index) {
    set_colour(index);
  }
  picture_.fill(colours_[0]);
  reset();
}

void Video::reset() {
  control_ = 0;
  scroll_x_ = 0;
  scroll_y_ = 0;
  palette_select_ = 0;
  interrupt_line_ = 0;
  mask_ = 0;
  status_ = 0;
}

void Video::set_colour(std::size_t index) {
  constexpr std::uint32_t kRepeat = 0x11;
  const std::uint32_t colour = palette_[index];
  colours_[index] =
      0xFF000000 | ((colour >> 8) & 15) * kRepeat << 16 | ((colour >> 4) & 15) * kRepeat << 8 | (colour & 15) * kRepeat;
}

// ---- the registers ----

std::uint8_t Video::read(int index) const {
  const Sprite& sprite = sprites_[sprite_select_];
  switch (index) {
  case 0x0:
    return control_;
  case 0x1:
    return static_cast<std::uint8_t>(scroll_x_);
  case 0x2:
    return static_cast<std::uint8_t>(scroll_x_ >> 8);
  case 0x3:
    return scroll_y_;
  case 0x4:
    return sprite_select_;
  case 0x5:
    return static_cast<std::uint8_t>(sprite.x);
  case 0x6:
    return static_cast<std::uint8_t>(sprite.x >> 8);
  case 0x7:
    return sprite.y;
  case 0x8:
    return static_cast<std::uint8_t>(sprite.tile);
  case 0x9:
    return static_cast<std::uint8_t>(sprite.attributes | (sprite.tile >> 8));
  case 0xA:
    return palette_select_;
  case 0xB:
    return static_cast<std::uint8_t>(palette_[palette_select_ >> 1] >> ((palette_select_ & 1) * 8));
  case 0xC:
    return static_cast<std::uint8_t>(counted(line_));
  case 0xD:
    return interrupt_line_;
  case 0xE:
    return mask_;
  default:
    return status_;
  }
}

void Video::write(int index, std::uint8_t value) {
  Sprite& sprite = sprites_[sprite_select_];
  const auto low = [value](std::uint16_t& number) { number = static_cast<std::uint16_t>((number & 0x100) | value); };
  const auto high = [value](std::uint16_t& number) {
    number = static_cast<std::uint16_t>((number & 0xFF) | (value & 1) << 8);
  };
  switch (index) {
  case 0x0:
    control_ = value;
    break;
  case 0x1:
    low(scroll_x_);
    break;
  case 0x2:
    high(scroll_x_);
    break;
  case 0x3:
    scroll_y_ = value;
    break;
  case 0x4:
    sprite_select_ = value & 0x3F;
    break;
  case 0x5:
    low(sprite.x);
    break;
  case 0x6:
    high(sprite.x);
    break;
  case 0x7:
    sprite.y = value;
    break;
  case 0x8:
    low(sprite.tile);
    break;
  case 0x9:
    high(sprite.tile);
    sprite.attributes = value & 0xFE;
    break;
  case 0xA:
    palette_select_ = value & 0x7F;
    break;
  case 0xB: {
    std::uint16_t& colour = palette_[palette_select_ >> 1];
    colour = static_cast<std::uint16_t>((palette_select_ & 1) != 0 ? (colour & 0xFF) | (value & 0x0F) << 8
                                                                   : (colour & 0xF00) | value);
    set_colour(palette_select_ >> 1);
    break;
  }
  case 0xD: {
    interrupt_line_ = value;
    const bool match = counted(line_) == value;
    if (match && !line_matched_) {
      status_ |= kLineInterrupt;
    }
    line_matched_ = match;
    break;
  }
  case 0xE:
    mask_ = value & (kBlankInterrupt | kLineInterrupt);
    break;
  case 0xF:
    status_ = static_cast<std::uint8_t>(status_ & ~value);
    break;
  default:
    break;
  }
}

bool Video::in_picture() const {
  const int line = counted(line_);
  return line >= kFirstActive && line < kFirstActive + kActiveLines;
}

// In 40 columns a page is 1K of characters and 1K of colours; in 80 it is all the characters or all the colours.
std::size_t Video::text_place(std::size_t address) const {
  constexpr std::size_t kColours = 0x800;
  const bool page = (control_ & kTextPage) != 0;
  if ((control_ & k80Columns) != 0) {
    return (address & 0x7FF) + (page ? kColours : 0);
  }
  return (address & 0x3FF) + (page ? 0x400 : 0) + ((address & 0x400) != 0 ? kColours : 0);
}

// ---- the beam ----

void Video::start_line(int line) {
  draw_to(kDotsPerLine);
  line_ = line;
  drawn_ = 0;
  const bool match = counted(line) == interrupt_line_;
  if (match && !line_matched_) {
    status_ |= kLineInterrupt;
  }
  line_matched_ = match;
  if (line == kBlankLine) {
    status_ |= kBlankInterrupt;
    wide_ = (control_ & k80Columns) != 0;
  }
  if (line % 2 == 0) {
    std::swap(graphics_, next_);
    draw_graphics(line / 2 + 1); // the chip makes a line while it sends the one before
  }
}

// A line's second time shows what the first did.
void Video::draw_to(int dot) {
  const int end = std::min(dot, kVisibleWidth);
  if (drawn_ >= end || line_ % 2 != 0 || line_ >= 2 * kVisibleLines) {
    return;
  }
  const int line = line_ / 2;
  const bool active_line = line >= kFirstActive && line < kFirstActive + kActiveLines;
  const bool text_on = (control_ & kTextOn) != 0;
  const bool in_front = (control_ & kTextInFront) != 0;
  const std::size_t page = !wide_ && (control_ & kTextPage) != 0 ? 0x400 : 0;
  const std::size_t border = (control_ & kBorderFromEnd) == 0 ? page : wide_ ? 0x7FF : 0x3FF + page;
  const int shift = wide_ ? 3 : 4;
  const std::size_t row = static_cast<std::size_t>((line - kFirstActive) / 8) * (wide_ ? 80 : 40) + page;
  std::uint32_t* out = &picture_[static_cast<std::size_t>(line) * kVisibleWidth];
  for (; drawn_ < end; ++drawn_) {
    const int x = drawn_ - kBorder;
    const bool active = active_line && x >= 0 && x < kVisibleWidth - 2 * kBorder;
    std::uint8_t text = 0;
    if (text_on) {
      const std::size_t place = active ? row + static_cast<std::size_t>(x >> shift) : border;
      const std::uint8_t shape = characters_[text_[place] * std::size_t{8} + static_cast<std::size_t>(line % 8)];
      const int bit = 7 - ((wide_ ? drawn_ : drawn_ / 2) & 7);
      const std::uint8_t colours = text_[0x800 + place];
      text = ((shape >> bit) & 1) != 0 ? colours >> 4 : colours & 15;
    }
    std::uint8_t index = text;
    if (active) {
      const std::uint8_t graphics = graphics_[static_cast<std::size_t>(x / 2)] & 0x3F;
      const bool text_shows = text_on && (in_front ? text != 0 : (graphics & 15) == 0);
      if (!text_shows) {
        index = graphics;
      }
    }
    out[drawn_] = colours_[index];
  }
}

// ---- the graphics ----

void Video::draw_graphics(int line) {
  next_.fill(0);
  line -= kFirstActive;
  if (line < 0 || line >= kActiveLines) {
    return;
  }
  const auto row = static_cast<std::size_t>(line);
  constexpr std::size_t kWidth = 320;
  switch (control_ & kGraphicsMode) {
  case kTileMap:
    draw_tiles(line);
    break;
  case kBitmap:
    for (std::size_t x = 0; x < kWidth; ++x) {
      constexpr std::size_t kColours = 0x2000;
      const std::uint8_t colours = vram_[kColours + row / 8 * 40 + x / 8];
      const bool set = ((vram_[row * 40 + x / 8] >> (7 - x % 8)) & 1) != 0;
      next_[x] = static_cast<std::uint8_t>(kBitmapPalette | (set ? colours >> 4 : colours & 15));
    }
    break;
  case kColourBitmap:
    for (std::size_t x = 0; x < kWidth; ++x) {
      const std::uint8_t pair = vram_[row * 80 + x / 4];
      next_[x] = static_cast<std::uint8_t>(kBitmapPalette | (x % 4 < 2 ? pair >> 4 : pair & 15));
    }
    break;
  default:
    break;
  }
  if ((control_ & kSpritesOn) != 0) {
    draw_sprites(line);
  }
}

// A map of 64 by 32 tiles.
void Video::draw_tiles(int line) {
  constexpr std::size_t kShown = 41;
  const auto place = static_cast<std::size_t>((line + scroll_y_) & 0xFF);
  for (std::size_t index = 0; index < kShown; ++index) {
    const std::size_t column = (scroll_x_ / 8 + index) % 64;
    const std::size_t entry = place / 8 * 128 + column * 2;
    const std::uint8_t attributes = vram_[entry + 1];
    std::size_t pattern = (((attributes & 1u) << 8) | vram_[entry]) * std::size_t{32} + place % 8 * 4;
    if ((attributes & kFlipY) != 0) {
      pattern ^= 7 * 4;
    }
    put_tile(index * 8 - scroll_x_ % 8, pattern, (attributes & kFlipX) != 0, attributes, false);
  }
}

void Video::draw_sprites(int line) {
  for (const Sprite& sprite : sprites_) {
    const int last = (sprite.attributes & kTall) != 0 ? 15 : 7;
    int row = (line - sprite.y) & 0xFF;
    if ((sprite.attributes & kSpriteOn) == 0 || row > last) {
      continue;
    }
    if ((sprite.attributes & kFlipY) != 0) {
      row = last - row;
    }
    const std::size_t pattern =
        (sprite.tile ^ static_cast<std::size_t>(row / 8)) * 32 + static_cast<std::size_t>(row % 8) * 4;
    put_tile(sprite.x, pattern, (sprite.attributes & kFlipX) != 0, sprite.attributes, true);
  }
}

// Eight dots. Those with priority, but for colour 0, hide the later sprites that haven't it.
void Video::put_tile(std::size_t x, std::size_t pattern, bool flipped, std::uint8_t attributes, bool sprite) {
  for (std::size_t dot = 0; dot < 8; ++dot) {
    const std::size_t from = flipped ? 7 - dot : dot;
    const std::uint8_t pair = vram_[pattern + from / 2];
    const auto colour = static_cast<std::uint8_t>(from % 2 == 0 ? pair >> 4 : pair & 15);
    std::uint8_t& out = next_[(x + dot) % kLineBuffer];
    if (sprite && (colour == 0 || ((attributes & kPriority) == 0 && (out & kPriority) != 0))) {
      continue;
    }
    out = static_cast<std::uint8_t>(colour | (attributes & (colour == 0 ? kPalette : kPalette | kPriority)));
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("aqplus_video", 1, [&] {
    archive.sync_array("text", std::span(text_));
    archive.sync_array("characters", std::span(characters_));
    archive.sync_array("vram", std::span(vram_));
    archive.sync_array("palette", std::span(palette_));
    for (Sprite& sprite : sprites_) {
      archive.sync("x", sprite.x);
      archive.sync("y", sprite.y);
      archive.sync("tile", sprite.tile);
      archive.sync("attributes", sprite.attributes);
    }
    archive.sync("control", control_);
    archive.sync("scroll_x", scroll_x_);
    archive.sync("scroll_y", scroll_y_);
    archive.sync("sprite_select", sprite_select_);
    archive.sync("palette_select", palette_select_);
    archive.sync("interrupt_line", interrupt_line_);
    archive.sync("mask", mask_);
    archive.sync("status", status_);
    archive.sync("wide", wide_);
    archive.sync("line", line_);
    archive.sync("drawn", drawn_);
    archive.sync("line_matched", line_matched_);
    archive.sync_array("graphics", std::span(graphics_));
    archive.sync_array("next", std::span(next_));
    archive.sync_array("picture", std::span(picture_));
  });
  if (archive.is_reading()) {
    for (std::size_t index = 0; index < palette_.size(); ++index) {
      set_colour(index);
    }
  }
}

} // namespace vitrine::cores::aquariusplus

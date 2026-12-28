// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/next/specnext_sprites.cpp and .h
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/specnext/sprites.h"

#include <cstddef>

namespace vitrine::cores::specnext {
namespace {

constexpr int kSize = 16;
constexpr int kCoordinates = 512; // positions have nine bits

// Attribute 2
constexpr int kXHigh = 0x01;
constexpr int kRotate = 0x02;
constexpr int kMirrorY = 0x04;
constexpr int kMirrorX = 0x08;
// Attribute 3
constexpr int kVisible = 0x80;
constexpr int kFiveBytes = 0x40;
constexpr int kPattern = 0x3F;
// Attribute 4 of an anchor
constexpr int kSixteenColours = 0x80;
constexpr int kPatternHalf = 0x40;
constexpr int kUnified = 0x20;
constexpr int kYHigh = 0x01;
// Attribute 4 of a relative sprite
constexpr int kRelativeMark = 0xC0; // 01 in these bits
constexpr int kRelative = 0x40;
constexpr int kRelativeHalf = 0x20;
constexpr int kRelativePattern = 0x01;

bool is_relative(const std::uint8_t* attributes) {
  return (attributes[3] & kFiveBytes) != 0 && (attributes[4] & kRelativeMark) == kRelative;
}

int signed_byte(int value) { return (value & 0x80) != 0 ? value - 0x100 : value; }

} // namespace

void Sprites::reset() {
  attributes_.fill(0);
  pattern_index_ = 0;
  attribute_index_ = 0;
  mirror_sprite_ = 0;
  tied_ = false;
  collision_ = false;
  stale_ = true;
}

// ---- the ports and registers ----
void Sprites::select(std::uint8_t value) {
  pattern_index_ = static_cast<std::uint16_t>(((value & 0x3F) << 8) | (value & 0x80));
  attribute_index_ = static_cast<std::uint16_t>((value & 0x7F) * kAttributes);
  tell_mirror();
}

void Sprites::write_pattern(std::uint8_t value) {
  patterns_[pattern_index_] = value;
  pattern_index_ = static_cast<std::uint16_t>((pattern_index_ + 1) % patterns_.size());
}

// A sprite of four attributes, by bit 6 of the fourth, ends there.
void Sprites::write_attribute(std::uint8_t value) {
  attributes_[attribute_index_] = value;
  stale_ = true;
  const std::size_t attribute = attribute_index_ % kAttributes;
  const bool last = attribute >= 4 || (attribute == 3 && (value & kFiveBytes) == 0);
  if (last) {
    const std::size_t sprite = (attribute_index_ / kAttributes + 1) % kSprites;
    attribute_index_ = static_cast<std::uint16_t>(sprite * kAttributes);
    tell_mirror();
  } else {
    ++attribute_index_;
  }
}

void Sprites::tell_mirror() {
  if (tied_) {
    mirror_sprite_ = static_cast<std::uint8_t>((attribute_index_ / kAttributes) | (pattern_index_ & 0x80));
  }
}

void Sprites::write_mirror_sprite(std::uint8_t value) {
  mirror_sprite_ = value;
  if (tied_) {
    pattern_index_ = static_cast<std::uint16_t>(((value & 0x3F) << 8) | (value & 0x80));
    attribute_index_ = static_cast<std::uint16_t>((value & 0x7F) * kAttributes);
  }
}

void Sprites::write_mirror_attribute(int attribute, std::uint8_t value, bool next_sprite) {
  attributes_[(mirror_sprite_ & 0x7Fu) * kAttributes + static_cast<std::size_t>(attribute)] = value;
  stale_ = true;
  if (next_sprite) {
    const int next = (mirror_sprite_ + 1) & 0x7F;
    write_mirror_sprite(static_cast<std::uint8_t>(next | (pattern_index_ & 0x80)));
  }
}

std::uint8_t Sprites::read_status() {
  const std::uint8_t status = collision_ ? 1 : 0;
  collision_ = false;
  return status;
}

// ---- where the sprites are ----
Sprites::Placed Sprites::place(const std::uint8_t* attributes) {
  Placed sprite;
  const int extra = (attributes[3] & kFiveBytes) != 0 ? attributes[4] : 0;
  sprite.x = attributes[0] | ((attributes[2] & kXHigh) << 8);
  sprite.y = attributes[1] | ((extra & kYHigh) << 8);
  sprite.rotate = (attributes[2] & kRotate) != 0;
  sprite.mirror_y = (attributes[2] & kMirrorY) != 0;
  sprite.mirror_x = (attributes[2] & kMirrorX) != 0;
  sprite.palette_offset = attributes[2] >> 4;
  sprite.sixteen_colours = (extra & kSixteenColours) != 0;
  sprite.pattern = (attributes[3] & kPattern) << 1;
  if (sprite.sixteen_colours && (extra & kPatternHalf) != 0) {
    ++sprite.pattern;
  }
  sprite.y_scale = (extra >> 1) & 3;
  sprite.x_scale = (extra >> 3) & 3;
  sprite.unified = (extra & kUnified) != 0;
  return sprite;
}

// A relative sprite's place is an offset from its anchor's. With a unified anchor, the anchor's turn, mirrors and size
// apply to the offset and to the sprite; with a composite one the sprite has its own.
Sprites::Placed Sprites::place_relative(const std::uint8_t* attributes, const Placed& anchor) {
  Placed sprite;
  const bool turn = anchor.unified && anchor.rotate;
  const bool flip_x = anchor.unified && anchor.mirror_x;
  const bool flip_y = anchor.unified && anchor.mirror_y;
  const int grow_x = anchor.unified ? anchor.x_scale : 0;
  const int grow_y = anchor.unified ? anchor.y_scale : 0;

  int offset_x = signed_byte(attributes[turn ? 1 : 0]);
  int offset_y = signed_byte(attributes[turn ? 0 : 1]);
  if (turn != flip_x) {
    offset_x = signed_byte(-offset_x & 0xFF);
  }
  if (flip_y) {
    offset_y = signed_byte(-offset_y & 0xFF);
  }
  sprite.x = (anchor.x + offset_x * (1 << grow_x)) & (kCoordinates - 1);
  sprite.y = (anchor.y + offset_y * (1 << grow_y)) & (kCoordinates - 1);

  const bool own_rotate = (attributes[2] & kRotate) != 0;
  const bool own_x = (attributes[2] & kMirrorX) != 0;
  const bool own_y = (attributes[2] & kMirrorY) != 0;
  if (anchor.unified) {
    sprite.rotate = anchor.rotate != own_rotate;
    sprite.mirror_x = flip_x != (turn ? own_y != own_rotate : own_x);
    sprite.mirror_y = flip_y != (turn ? own_x != own_rotate : own_y);
    sprite.x_scale = grow_x;
    sprite.y_scale = grow_y;
  } else {
    sprite.rotate = own_rotate;
    sprite.mirror_x = own_x;
    sprite.mirror_y = own_y;
    sprite.y_scale = (attributes[4] >> 1) & 3;
    sprite.x_scale = (attributes[4] >> 3) & 3;
  }

  // here the X position's high bit says that the palette offset is relative too
  const int palette_offset = attributes[2] >> 4;
  const bool palette_relative = (attributes[2] & kXHigh) != 0;
  sprite.palette_offset = (palette_offset + (palette_relative ? anchor.palette_offset : 0)) & 0x0F;

  sprite.sixteen_colours = anchor.sixteen_colours;
  sprite.pattern = (attributes[3] & kPattern) << 1;
  if (sprite.sixteen_colours && (attributes[4] & kRelativeHalf) != 0) {
    ++sprite.pattern;
  }
  if ((attributes[4] & kRelativePattern) != 0) {
    sprite.pattern = (sprite.pattern + anchor.pattern) & 0x7F;
  }
  return sprite;
}

void Sprites::place_all() {
  stale_ = false;
  placed_count_ = 0;
  Placed anchor;
  bool anchor_visible = false;
  for (std::size_t number = 0; number < kSprites; ++number) {
    const std::uint8_t* attributes = &attributes_[number * kAttributes];
    const bool relative = is_relative(attributes);
    bool visible = (attributes[3] & kVisible) != 0;
    if (!relative) {
      anchor_visible = visible;
      anchor = place(attributes);
    }
    visible = visible && anchor_visible;
    if (visible) {
      placed_[placed_count_++] = relative ? place_relative(attributes, anchor) : anchor;
    }
  }
}

// ---- drawing ----
void Sprites::draw_line(int y, std::uint8_t transparent, bool zero_on_top, Line& line) {
  line.fill(0);
  if (stale_) {
    place_all();
  }
  for (std::size_t index = 0; index < placed_count_; ++index) {
    const Placed& sprite = placed_[zero_on_top ? placed_count_ - 1 - index : index];
    const int top = sprite.y >= kHeight ? sprite.y - kCoordinates : sprite.y;
    const int row = y - top;
    if (row >= 0 && row < (kSize << sprite.y_scale)) {
      draw(sprite, row >> sprite.y_scale, transparent, line);
    }
  }
}

void Sprites::draw(const Placed& sprite, int row, std::uint8_t transparent, Line& line) {
  const int left = sprite.x >= kWidth ? sprite.x - kCoordinates : sprite.x;
  const int width = kSize << sprite.x_scale;
  const int y = sprite.mirror_y ? kSize - 1 - row : row;
  // a pattern of 16 colours takes half of one of 256
  const std::size_t base = static_cast<std::size_t>(
      sprite.sixteen_colours ? sprite.pattern * 0x80 : (sprite.pattern >> 1) * 0x100);
  for (int place = 0; place < width; ++place) {
    const int across = left + place;
    if (across < 0 || across >= kWidth) {
      continue;
    }
    const int step = place >> sprite.x_scale;
    const int x = sprite.mirror_x ? kSize - 1 - step : step;
    const int offset = sprite.rotate ? (kSize - 1 - x) * kSize + y : y * kSize + x;
    int colour = 0;
    if (sprite.sixteen_colours) {
      const int pair = patterns_[base + static_cast<std::size_t>(offset >> 1)];
      colour = (offset & 1) != 0 ? pair & 0x0F : pair >> 4;
      if (colour == (transparent & 0x0F)) {
        continue;
      }
      colour |= sprite.palette_offset << 4;
    } else {
      colour = patterns_[base + static_cast<std::size_t>(offset)];
      if (colour == transparent) {
        continue;
      }
      colour = (colour + (sprite.palette_offset << 4)) & 0xFF;
    }
    std::uint16_t& pixel = line[static_cast<std::size_t>(across)];
    collision_ = collision_ || (pixel & kOpaque) != 0;
    pixel = static_cast<std::uint16_t>(kOpaque | colour);
  }
}

void Sprites::sync_state(emu::StateArchive& archive) {
  archive.section("sprites", 1, [&] {
    archive.sync_array("patterns", std::span(patterns_));
    archive.sync_array("attributes", std::span(attributes_));
    archive.sync("pattern_index", pattern_index_);
    archive.sync("attribute_index", attribute_index_);
    archive.sync("mirror_sprite", mirror_sprite_);
    archive.sync("tied", tied_);
    archive.sync("collision", collision_);
  });
  stale_ = true;
}

} // namespace vitrine::cores::specnext

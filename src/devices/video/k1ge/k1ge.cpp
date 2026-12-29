// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ngp/kge/ (all of it)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/video/k1ge/k1ge.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// Places in the chip's 16K.
constexpr std::size_t kWindow = 0x002, kPictureLines = 0x006, kStatus = 0x010, kFrame = 0x012;
constexpr std::size_t kSpriteScroll = 0x020, kOrder = 0x030, kPlaneScroll = 0x032;
constexpr std::size_t kGreys = 0x100, kGreysEnd = 0x118, kBackground = 0x118;
constexpr std::size_t kColours = 0x200, kColoursEnd = 0x400;
constexpr std::size_t kLight = 0x400, kLightSpeed = 0x402, kReset = 0x7E0, kInput = 0x7FE;
constexpr std::size_t kSpriteTable = 0x800, kSpriteTableEnd = 0x900, kSpriteColours = 0xC00, kSpriteColoursEnd = 0xC40;
constexpr std::size_t kMaps = 0x1000, kMapSize = 0x800, kCharacters = 0x2000;

// Places among the 256 colours, with the chip's own way of colouring and with the older one's.
constexpr unsigned kOldSprites = 0xC0, kOldPlanes = 0xD0, kBackgroundColours = 0xF0, kFrameColours = 0xF8;

// The registers that both chips keep, with the bits that stay.
constexpr std::uint8_t kept_bits(std::size_t address) {
  switch (address) {
  case 0x000:
    return 0xC0;
  case 0x002:
  case 0x003:
  case 0x004:
  case 0x005:
  case 0x006:
  case kSpriteScroll:
  case kSpriteScroll + 1:
  case kPlaneScroll:
  case kPlaneScroll + 1:
  case kPlaneScroll + 2:
  case kPlaneScroll + 3:
  case kLightSpeed:
    return 0xFF;
  case kFrame:
    return 0x87;
  case kOrder:
    return 0x80;
  default:
    return 0;
  }
}

} // namespace

void K1ge::power_on() {
  memory_ = {};
  memory_[0] = 0xC0;
  memory_[kPictureLines] = kLines - 1;
  memory_[kLight] = 0x07;
  memory_[kLightSpeed] = 0x80;
  clock_ = 0;
  next_ = kBlankStart;
  line_ = 0;
  drawn_ = 0;
  ready_ = false;
  tile_count_ = 0;
}

std::uint8_t K1ge::read(std::uint32_t address) const {
  address &= kMemory - 1;
  switch (address) {
  case 0x008:
    return static_cast<std::uint8_t>(clock_ >> 2 & 0xFF);
  case 0x009:
    return static_cast<std::uint8_t>(line_);
  case kStatus:
    return line_ >= kHeight ? 0x40 : 0;
  case kInput:
    return 0x3F;
  default:
    return memory_[address];
  }
}

void K1ge::write(std::uint32_t address, std::uint8_t value, bool system) {
  address &= kMemory - 1;
  const bool later = kind_ == K1geKind::K2ge;
  std::uint8_t kept = kept_bits(address);
  if (address >= kMaps || (address >= kSpriteTable && address < kSpriteTableEnd)) {
    kept = 0xFF;
  } else if (address >= kGreys && address < kGreysEnd) {
    kept = (address & 3) != 0 ? 0x07 : 0;
  } else if (address >= kColours && address < kColoursEnd) {
    kept = (address & 1) != 0 ? 0x0F : 0xFF;
    kept = later ? kept : 0;
  } else if (address >= kSpriteColours && address < kSpriteColoursEnd) {
    kept = later ? 0x0F : 0;
  } else if (address == kBackground) {
    kept = 0xFF;
  } else if (address == kMode) {
    kept = later && system ? 0x80 : 0;
  }
  if (address == kReset && value == 0x52) {
    catch_up();
    memory_[0] = 0xC0;
    memory_[kPictureLines] = kLines - 1;
    memory_[kOrder] = 0;
    return;
  }
  if (address == kLight) {
    memory_[address] = static_cast<std::uint8_t>((value & 0xF8) | 0x07);
    return;
  }
  if (kept == 0) {
    return;
  }
  value &= kept;
  if (memory_[address] != value) {
    catch_up();
    memory_[address] = value;
  }
}

// ---- the picture ----
void K1ge::catch_up() { draw_to(std::min(clock_ / kDotClocks, kWidth)); }

// The chip looks a line's sprites up before it. What a program writes during the line comes too late for them, though
// not for the planes.
void K1ge::look_up_sprites() {
  ready_ = true;
  tile_count_ = 0;
  unsigned last_x = 0;
  unsigned last_y = 0;
  for (std::size_t index = 0; index < kSprites; ++index) {
    const std::size_t at = kSpriteTable + index * 4;
    const unsigned how = memory_[at + 1];
    const bool follows_down = (how & 0x02) != 0, follows_across = (how & 0x04) != 0;
    const unsigned x = (memory_[at + 2] + (follows_across ? last_x : 0U)) & 0xFF;
    const unsigned y = (memory_[at + 3] + (follows_down ? last_y : 0U)) & 0xFF;
    last_x = x;
    last_y = y;
    const unsigned priority = how >> 3 & 3;
    const unsigned row = (static_cast<unsigned>(line_) - y - memory_[kSpriteScroll + 1]) & 0xFF;
    if (priority == 0 || row >= 8) {
      continue;
    }
    Tile& tile = tiles_[tile_count_++];
    tile.x = static_cast<std::uint8_t>((x + memory_[kSpriteScroll]) & 0xFF);
    tile.row = static_cast<std::uint8_t>((how & 0x40) != 0 ? 7 - row : row);
    tile.character = static_cast<std::uint16_t>(memory_[at] | (how & 1) << 8);
    tile.priority = static_cast<std::uint8_t>(priority);
    tile.palette = how >> 5 & 1;
    tile.colours = static_cast<std::uint8_t>((memory_[kSpriteColours + index] & 0x0F) * 4);
    tile.mirrored = (how & 0x80) != 0;
  }
}

std::uint8_t K1ge::character_dot(unsigned character, unsigned row, unsigned column) const {
  const std::size_t at = kCharacters + character * 16 + row * 2 + (column < 4 ? 1 : 0);
  return static_cast<std::uint8_t>(memory_[at] >> ((3 - (column & 3)) * 2) & 3);
}

K1ge::Dot K1ge::plane_dot(unsigned plane, unsigned x, unsigned y) const {
  x = (x + memory_[kPlaneScroll + plane * 2]) & 0xFF;
  y = (y + memory_[kPlaneScroll + 1 + plane * 2]) & 0xFF;
  const std::size_t at = kMaps + plane * kMapSize + ((y >> 3) * 32 + (x >> 3)) * 2;
  const unsigned how = memory_[at + 1];
  const unsigned column = (how & 0x80) != 0 ? 7 - (x & 7) : x & 7;
  const unsigned row = (how & 0x40) != 0 ? 7 - (y & 7) : y & 7;
  const unsigned dot = character_dot(memory_[at] | (how & 1) << 8, row, column);
  if (dot == 0) {
    return {};
  }
  Dot found;
  found.there = true;
  const unsigned palette = how >> 5 & 1;
  if (native()) {
    found.colour = static_cast<std::uint8_t>((how >> 1 & 15) * 4 + dot);
  } else {
    const unsigned grey = memory_[kGreys + (plane + 1) * 8 + palette * 4 + dot];
    found.colour = static_cast<std::uint8_t>(kind_ == K1geKind::K2ge ? palette * 8 + grey : grey);
  }
  return found;
}

K1ge::Dot K1ge::sprite_dot(unsigned x) const {
  for (std::size_t index = 0; index < tile_count_; ++index) {
    const Tile& tile = tiles_[index];
    const unsigned column = (x - tile.x) & 0xFF;
    if (column >= 8) {
      continue;
    }
    const unsigned dot = character_dot(tile.character, tile.row, tile.mirrored ? 7 - column : column);
    if (dot == 0) {
      continue;
    }
    Dot found;
    found.there = true;
    found.priority = tile.priority;
    if (native()) {
      found.colour = static_cast<std::uint8_t>(tile.colours + dot);
    } else {
      const unsigned grey = memory_[kGreys + tile.palette * 4U + dot];
      found.colour = static_cast<std::uint8_t>(kind_ == K1geKind::K2ge ? tile.palette * 8 + grey : grey);
    }
    return found;
  }
  return {};
}

std::uint16_t K1ge::colour(unsigned index) const {
  const std::size_t at = kColours + index * 2;
  return static_cast<std::uint16_t>(memory_[at] | memory_[at + 1] << 8);
}

void K1ge::draw_to(int end) {
  if (line_ >= kHeight) {
    return;
  }
  if (!ready_) {
    look_up_sprites();
  }
  if (drawn_ >= end) {
    return;
  }
  const bool coloured = kind_ == K1geKind::K2ge;
  const bool own = native();
  const auto y = static_cast<unsigned>(line_);
  std::uint16_t* const row = picture_.data() + static_cast<std::size_t>(line_) * kWidth;
  const unsigned left = memory_[kWindow], top = memory_[kWindow + 1];
  const unsigned wide = memory_[kWindow + 2], high = memory_[kWindow + 3];
  const bool in_rows = y >= top && y < top + high;
  // The manual wants 10 in the upper bits for the background's colour. Ogre Battle has 00 there and wants it too.
  const bool has_background = (memory_[kBackground] & 0x40) == 0;
  const unsigned front = (memory_[kOrder] & 0x80) != 0 ? 1 : 0; // the plane
  const auto shown = [&](unsigned base, unsigned index) {
    return coloured ? colour(base + index) : static_cast<std::uint16_t>(index);
  };
  for (; drawn_ < end; ++drawn_) {
    const auto x = static_cast<unsigned>(drawn_);
    std::uint16_t value = 0;
    if (!in_rows || x < left || x >= left + wide) {
      value = shown(kFrameColours, memory_[kFrame] & 7U);
    } else {
      const Dot sprite = sprite_dot(x);
      const std::array<Dot, 2> planes = {plane_dot(0, x, y), plane_dot(1, x, y)};
      // From the front: a sprite of 3, a plane, a sprite of 2, the other plane, a sprite of 1.
      const Dot& first = planes[front];
      const Dot& second = planes[1 - front];
      const auto of_plane = [&](unsigned plane, const Dot& dot) {
        return shown(own ? 0x40 + plane * 0x40 : kOldPlanes + plane * 0x10, dot.colour);
      };
      if (sprite.there && (sprite.priority == 3 || (!first.there && (sprite.priority == 2 || !second.there)))) {
        value = shown(own ? 0 : kOldSprites, sprite.colour);
      } else if (first.there) {
        value = of_plane(front, first);
      } else if (second.there) {
        value = of_plane(1 - front, second);
      } else if (has_background) {
        value = shown(kBackgroundColours, memory_[kBackground] & 7U);
      }
    }
    if (!coloured && (memory_[kFrame] & 0x80) != 0) {
      value ^= 7;
    }
    row[x] = value;
  }
}

void K1ge::sync_state(emu::StateArchive& archive) {
  archive.sync_array("memory", std::span(memory_));
  archive.sync("clock", clock_);
  archive.sync("next", next_);
  archive.sync("line", line_);
  archive.sync("drawn", drawn_);
  archive.sync("ready", ready_);
  auto tiles = static_cast<std::uint32_t>(tile_count_);
  archive.sync("tiles", tiles);
  tile_count_ = std::min<std::size_t>(tiles, kSprites);
  for (Tile& tile : tiles_) {
    archive.sync("tile_x", tile.x);
    archive.sync("tile_row", tile.row);
    archive.sync("tile_character", tile.character);
    archive.sync("tile_priority", tile.priority);
    archive.sync("tile_colours", tile.colours);
    archive.sync("tile_palette", tile.palette);
    archive.sync("tile_mirrored", tile.mirrored);
  }
  archive.sync_array("picture", std::span(picture_));
}

} // namespace vitrine::devices

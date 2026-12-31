// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Wilbert Pol
// Derived from: MAME @ db241df3f0 src/devices/video/huc6261.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/video/huc6261/huc6261.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {
namespace {

enum Register : unsigned {
  kControl = 0x00,
  kAddress = 0x01,
  kWriteColour = 0x02,
  kReadColour = 0x03,
  kOffsets = 0x04, // four
  kPriorities = 0x08,
  kKingPriorities = 0x09,
  kKeys = 0x0A, // Y, U and V
  kCellophaneColour = 0x0D,
  kCellophaneControl = 0x0E,
  kCellophaneSprites = 0x0F,
  kCellophaneParts = 0x10, // three pairs
  kRegisters = 0x16,
};
constexpr std::uint16_t kLayerBits = 0x7F00; // these count from the next line, the others from the next field
constexpr std::uint32_t kBlack = 0x008080;

} // namespace

void HuC6261::reset() {
  palette_.fill(0);
  address_ = latch_ = 0;
  selected_ = 0;
  control_ = next_control_ = 0;
  offsets_.fill(0);
  priorities_.fill(0);
  ranks_.fill(0);
  keys_.fill(0);
  cellophane_colour_ = cellophane_control_ = 0;
  cellophane_sprites_ = 0xFF;
  cellophane_parts_.fill(0);
  was_interlaced_ = odd_field_ = false;
}

// ---- the registers ----

std::uint16_t HuC6261::peek(int port) const {
  if ((port & 1) == 0) {
    const bool showing = line_ >= kFirstLine && line_ < kFirstLine + kLines && clock_ < kSyncStart;
    return static_cast<std::uint16_t>((showing ? 0x8000 : 0) | (odd_field_ ? 0x4000 : 0) | line_ << 5 | selected_);
  }
  switch (selected_) {
  case kControl:
    return next_control_;
  case kAddress:
    return address_;
  case kWriteColour:
  case kReadColour:
    return latch_;
  case kPriorities:
    return static_cast<std::uint16_t>(priorities_[kTiles] | priorities_[kSprites] << 4 | priorities_[kRainbow] << 8);
  case kKingPriorities:
    return static_cast<std::uint16_t>(priorities_[0] | priorities_[1] << 4 | priorities_[2] << 8 |
                                      priorities_[3] << 12);
  case kCellophaneColour:
    return cellophane_colour_;
  case kCellophaneControl:
    return cellophane_control_;
  case kCellophaneSprites:
    return cellophane_sprites_;
  default:
    break;
  }
  if (selected_ >= kOffsets && selected_ < kPriorities) {
    return offsets_[selected_ - kOffsets];
  }
  if (selected_ >= kKeys && selected_ < kCellophaneColour) {
    return keys_[selected_ - kKeys];
  }
  if (selected_ >= kCellophaneParts && selected_ < kRegisters) {
    return cellophane_parts_[selected_ - kCellophaneParts];
  }
  return 0xFFFF;
}

std::uint16_t HuC6261::read(int port) {
  const std::uint16_t value = peek(port);
  if ((port & 1) != 0 && (selected_ == kWriteColour || selected_ == kReadColour)) {
    address_ = (address_ + 1) & 0x1FF;
    latch_ = palette_[address_];
  }
  return value;
}

void HuC6261::write(int port, std::uint16_t value) {
  constexpr std::uint8_t kPriority = 7;
  if ((port & 1) == 0) {
    selected_ = value & 0x1F;
    return;
  }
  switch (selected_) {
  case kControl:
    next_control_ = value;
    return;
  case kAddress:
    address_ = value & 0x1FF;
    latch_ = palette_[address_];
    return;
  case kWriteColour:
    latch_ = value;
    palette_[address_] = value;
    address_ = (address_ + 1) & 0x1FF;
    return;
  case kPriorities:
    priorities_[kTiles] = value & kPriority;
    priorities_[kSprites] = value >> 4 & kPriority;
    priorities_[kRainbow] = value >> 8 & kPriority;
    return;
  case kKingPriorities:
    for (unsigned layer = 0; layer < 4; ++layer) {
      priorities_[layer] = value >> (layer * 4) & kPriority;
    }
    return;
  case kCellophaneColour:
    cellophane_colour_ = value;
    return;
  case kCellophaneControl:
    cellophane_control_ = value;
    return;
  case kCellophaneSprites:
    cellophane_sprites_ = value;
    return;
  default:
    break;
  }
  if (selected_ >= kOffsets && selected_ < kPriorities) {
    offsets_[selected_ - kOffsets] = static_cast<std::uint16_t>(selected_ == kPriorities - 1 ? value & 0xFF : value);
  } else if (selected_ >= kKeys && selected_ < kCellophaneColour) {
    keys_[selected_ - kKeys] = value;
  } else if (selected_ >= kCellophaneParts && selected_ < kRegisters) {
    cellophane_parts_[selected_ - kCellophaneParts] = value & 0xFFF;
  }
}

// ---- the lines ----

void HuC6261::begin_line(int line) {
  line_ = line;
  clock_ = 0;
  drawn_ = 0;
  if (line == 0) {
    control_ = next_control_;
    // the fields take turns, the odd one first
    odd_field_ = interlaced() && (!was_interlaced_ || !odd_field_);
    was_interlaced_ = interlaced();
  } else {
    control_ = static_cast<std::uint16_t>((control_ & ~kLayerBits) | (next_control_ & kLayerBits));
  }
  order_layers();
}

// The layers by their priorities. Two with the same shouldn't be; the manual says how cleared registers come out, and
// this goes on from there: the HuC6271, the HuC6272's from the first, the tiles and the sprites, from the back.
void HuC6261::order_layers() {
  constexpr std::array<std::uint8_t, kLayers> kFromBehind{kRainbow, 0, 1, 2, 3, kTiles, kSprites};
  constexpr unsigned kTilesOn = 8, kSpritesOn = 9, kKingOn = 10, kRainbowOn = 14;
  constexpr unsigned kLevels = 8;
  const auto enabled = [this](unsigned layer) {
    const unsigned bit = layer == kTiles     ? kTilesOn
                         : layer == kSprites ? kSpritesOn
                         : layer == kRainbow ? kRainbowOn
                                             : kKingOn + layer;
    return (control_ >> bit & 1) != 0;
  };
  ranks_.fill(0);
  std::uint8_t rank = 1;
  for (unsigned level = 0; level < kLevels; ++level) {
    for (const std::uint8_t layer : kFromBehind) {
      if (enabled(layer) && priorities_[layer] == level) {
        ranks_[layer] = rank++;
      }
    }
  }
}

void HuC6261::key(PictureLine& rainbow) const {
  const bool cleared = (keys_[0] | keys_[1] | keys_[2]) == 0;
  const auto taken = [&](Yuv dot) {
    if (cleared) {
      return dot == 0;
    }
    for (unsigned part = 0; part < 3; ++part) {
      const unsigned level = dot >> (16 - part * 8) & 0xFF;
      if (level < (keys_[part] & 0xFFU) || level > unsigned{keys_[part]} >> 8) {
        return false;
      }
    }
    return true;
  };
  for (std::uint32_t& dot : rainbow) {
    dot = !fast() && taken(dot & 0xFFFFFF) ? 0 : dot | kDirect;
  }
}

void HuC6261::draw(int to, const Sources& sources, std::span<std::uint32_t> out) {
  const int step = fast() ? 1 : kSlowDot;
  const int dot_clocks_now = dot_clocks();
  const int picture = fast() ? kFastPictureStart : kPictureStart;
  const int end = std::clamp((to - kLeft) / step, 0, kClocks / step);
  int last_dot = -1, last_place = -1;
  // what the last dot was mixed from: most are like the one before
  bool mixed = false;
  std::uint16_t back = 0, front = 0;
  std::uint32_t king = 0, rainbow = 0, colour_now = 0;
  // The dot of the HuC6270s and the place in the picture, each with the clock that its next one begins at.
  int clock = kLeft + drawn_ * step;
  int dot = clock / dot_clocks_now, next_dot = (dot + 1) * dot_clocks_now;
  int place = clock < picture ? -1 : (clock - picture) / kSlowDot, next_place = picture + (place + 1) * kSlowDot;
  for (; drawn_ < end; ++drawn_, clock += step) {
    while (clock >= next_dot) {
      ++dot;
      next_dot += dot_clocks_now;
    }
    while (clock >= next_place) {
      ++place;
      next_place += kSlowDot;
    }
    if (dot != last_dot || place != last_place) {
      last_dot = dot;
      last_place = place;
      const bool inside = place >= 0 && place < kPictureWidth;
      const auto index = static_cast<std::size_t>(place);
      const auto at = static_cast<std::size_t>(dot);
      const std::uint16_t new_back = sources.back[at], new_front = sources.front[at];
      const std::uint32_t new_king = inside ? sources.king[index] : 0;
      const std::uint32_t new_rainbow = inside ? sources.rainbow[index] : 0;
      if (!mixed || new_back != back || new_front != front || new_king != king || new_rainbow != rainbow) {
        mixed = true;
        back = new_back;
        front = new_front;
        king = new_king;
        rainbow = new_rainbow;
        colour_now = mix(back, front, king, rainbow);
      }
    }
    out[static_cast<std::size_t>(drawn_)] = colour_now;
  }
}

// ---- one dot ----

HuC6261::Yuv HuC6261::widen(std::uint16_t entry) {
  return static_cast<Yuv>((entry & 0xFF00) << 8 | (entry & 0xF0) << 8 | (entry & 0x0F) << 4);
}

// As a JPEG's colours: the other way round of what the HuC6271's manual has for making them.
std::uint32_t HuC6261::rgb(Yuv colour) {
  constexpr std::int32_t kOne = 1 << 16;
  constexpr std::int32_t kRedV = 91881, kGreenU = 22554, kGreenV = 46802, kBlueU = 116130;
  const auto y = static_cast<std::int32_t>(colour >> 16 & 0xFF);
  const std::int32_t u = static_cast<std::int32_t>(colour >> 8 & 0xFF) - 128;
  const std::int32_t v = static_cast<std::int32_t>(colour & 0xFF) - 128;
  const auto level = [y](std::int32_t more) {
    return static_cast<std::uint32_t>(std::clamp(y + ((more + kOne / 2) >> 16), 0, 255));
  };
  return 0xFF000000 | level(kRedV * v) << 16 | level(-kGreenU * u - kGreenV * v) << 8 | level(kBlueU * u);
}

// So many eighths of each, for Y, U and V.
HuC6261::Yuv HuC6261::blend(std::uint16_t front_parts, Yuv front, std::uint16_t back_parts, Yuv back) {
  constexpr int kWhole = 8;
  const auto part = [](Yuv colour, int which, int middle, std::uint16_t parts) {
    const int level = static_cast<int>(colour >> (which * 8) & 0xFF) - middle;
    return level * (parts >> (which * 4) & 15) / kWhole;
  };
  Yuv out = 0;
  for (int which = 0; which < 3; ++which) {
    const int middle = which == 2 ? 0 : 128;
    const int level = part(back, which, middle, back_parts) + part(front, which, middle, front_parts) + middle;
    out |= static_cast<Yuv>(std::clamp(level, 0, 255)) << (which * 8);
  }
  return out;
}

// Which pair of the cellophane's parts a layer takes: 1 to 3, or 0 for none.
int HuC6261::cellophane(unsigned layer) const {
  const unsigned shift = layer == kTiles ? 0 : layer == kSprites ? 2 : layer == kRainbow ? 12 : 4 + layer * 2;
  return cellophane_control_ >> shift & 3;
}

// Where a layer's colours begin in the palette.
unsigned HuC6261::offset(unsigned layer) const {
  const std::uint16_t pair = layer >= kRainbow ? offsets_[3] : layer >= kTiles ? offsets_[0] : offsets_[1 + layer / 2];
  const bool upper = layer == kSprites || (layer < kTiles && (layer & 1) != 0);
  return (upper ? unsigned{pair} >> 8 : pair & 0xFFU) * 2;
}

std::uint32_t HuC6261::mix(std::uint16_t back, std::uint16_t front, std::uint32_t king, std::uint32_t rainbow) const {
  constexpr unsigned kSprite = 0x100;
  constexpr int kBehindAll = 1, kBeforeAll = 3; // the cellophane's own colour
  // The front HuC6270 covers the back one, unless the two make one picture of 256 colours.
  constexpr unsigned kCombine = 0x18F, kUpperHalf = 0x180;
  unsigned dot = (front & 15) != 0 ? front : back;
  if ((control_ & 0x80) != 0 && (front & kCombine) > kUpperHalf) {
    dot = (front & 15U) | (back & 15U) << 4 | kSprite;
  } else if ((control_ & 0x40) != 0 && ((front ^ kSprite) & kCombine) > kUpperHalf) {
    dot = (front & 15U) | (back & 15U) << 4;
  }

  if (fast() || cellophane_control_ == 0) { // nothing shows through: the layer in front alone is seen
    unsigned rank = 0, layer = 0, value = 0;
    bool direct = false;
    const auto over = [&](unsigned its_layer, bool its_direct, unsigned its_value) {
      if (ranks_[its_layer] != 0 && ranks_[its_layer] >= rank) {
        rank = ranks_[its_layer];
        layer = its_layer;
        direct = its_direct;
        value = its_value;
      }
    };
    if ((dot & 15) != 0) {
      over((dot & kSprite) != 0 ? kSprites : kTiles, false, dot);
    }
    if ((king >> 28) != 0) {
      over((king >> 28) - 1, (king & kDirect) != 0, king);
    }
    if (rainbow != 0) {
      over(kRainbow, (rainbow & kDirect) != 0, rainbow);
    }
    if (rank == 0) {
      return rgb((control_ & kLayerBits) != 0 ? colour(0) : kBlack);
    }
    return rgb(direct ? value & 0xFFFFFF : colour((value & 0xFF) + offset(layer)));
  }

  struct Part {
    std::uint8_t rank = 0;
    std::uint8_t layer = 0;
    Yuv colour = 0;
  };
  std::array<Part, 3> parts{};
  const auto set = [&](Part& part, unsigned layer, bool direct, unsigned value) {
    part.layer = static_cast<std::uint8_t>(layer);
    part.rank = ranks_[layer];
    part.colour = direct ? value & 0xFFFFFF : colour((value & 0xFF) + offset(layer));
  };
  if ((dot & 15) != 0) {
    set(parts[0], (dot & kSprite) != 0 ? kSprites : kTiles, false, dot);
  }
  if ((king >> 28) != 0) {
    set(parts[1], (king >> 28) - 1, (king & kDirect) != 0, king);
  }
  if (rainbow != 0) {
    set(parts[2], kRainbow, (rainbow & kDirect) != 0, rainbow);
  }
  // from the back to the front
  const auto sort = [&parts](std::size_t first, std::size_t second) {
    if (parts[first].rank > parts[second].rank) {
      std::swap(parts[first], parts[second]);
    }
  };
  sort(0, 1);
  sort(1, 2);
  sort(0, 1);

  const bool blends = !fast();
  const int mode = blends ? cellophane_control_ >> 14 : 0;
  Yuv out = kBlack;
  if (mode == kBehindAll) {
    out = widen(cellophane_colour_);
  } else if (mode != kBeforeAll && (control_ & kLayerBits) != 0) {
    out = colour(0);
  }
  bool covered = false;
  for (const Part& part : parts) {
    if (part.rank == 0) {
      continue;
    }
    const int set_of_parts = blends ? cellophane(part.layer) : 0;
    const bool let = part.layer != kSprites || (cellophane_sprites_ >> (dot >> 4 & 15) & 1) != 0;
    if (set_of_parts != 0 && let && (mode == kBehindAll || covered)) {
      const auto pair = static_cast<std::size_t>(set_of_parts - 1) * 2;
      out = blend(cellophane_parts_[pair], part.colour, cellophane_parts_[pair + 1], out);
    } else {
      out = part.colour;
    }
    covered = true;
  }
  if (mode == kBeforeAll) {
    const Yuv over = widen(cellophane_colour_);
    out = covered ? blend(cellophane_parts_[0], over, cellophane_parts_[1], out) : over;
  }
  return rgb(out);
}

void HuC6261::sync_state(emu::StateArchive& archive) {
  archive.section("huc6261", 1, [&] {
    archive.sync_array("palette", std::span(palette_));
    archive.sync("address", address_);
    archive.sync("latch", latch_);
    archive.sync("selected", selected_);
    archive.sync("control", control_);
    archive.sync("next_control", next_control_);
    archive.sync_array("offsets", std::span(offsets_));
    archive.sync_array("priorities", std::span(priorities_));
    archive.sync_array("ranks", std::span(ranks_));
    archive.sync_array("keys", std::span(keys_));
    archive.sync("cellophane_colour", cellophane_colour_);
    archive.sync("cellophane_control", cellophane_control_);
    archive.sync("cellophane_sprites", cellophane_sprites_);
    archive.sync_array("cellophane_parts", std::span(cellophane_parts_));
    archive.sync("was_interlaced", was_interlaced_);
    archive.sync("odd_field", odd_field_);
    archive.sync("line", line_);
    archive.sync("clock", clock_);
    archive.sync("drawn", drawn_);
    address_ &= 0x1FF;
    selected_ &= 0x1F;
    drawn_ = std::max(drawn_, 0);
  });
}

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Grgo Ružičanin and funacan contributors
// Derived from: Funacan @ 7517ca0727 src/video/ppu.{h,cpp}
// Modifications: Copyright (C) 2026 Vitrine contributors

// The registers' words, from 000h: the status, the line, the column and the mode, whose bits 7 to 4 show the
// tilemaps, 3 the sprites, 2 the fifth layer, and 1 and 0 the windows; bit 8 is for 320 dots and 9 for 224 lines.
//
//   010h  the sprites: their list, their number less one, 013h bit 0 for 256 colours
//   080h  four tilemaps of 010h words each: flags, modes, scroll X and Y, map, tiles, a table of scrolls, one of lines
//   0C0h  the fifth layer: flags, modes, X and Y in 24 bits, four coefficients, map, tiles, four tables
//   0E8h  two windows of four words each: control, table, scroll X and Y
//   0F8h  the tilemaps' depths
//
// Addresses in registers count 32 bits.

#include "devices/video/um6618/um6618.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kBlack = 0xFF000000;

constexpr unsigned kSpriteList = 0x10;
constexpr unsigned kSpriteCount = 0x11;
constexpr unsigned kSpriteDepth = 0x13;
constexpr unsigned kTilemap = 0x80;
constexpr unsigned kTurnedLayer = 0xC0;
constexpr unsigned kWindow = 0xE8;
constexpr unsigned kDepths = 0xF8;

struct Size {
  int x;
  int y;
};

constexpr Size mosaic_of(unsigned flags) {
  constexpr std::array<Size, 8> kSizes = {{{1, 1}, {2, 2}, {4, 2}, {4, 4}, {4, 8}, {8, 8}, {16, 8}, {16, 16}}};
  return kSizes[flags & 7];
}

// The widths and heights of maps, as powers of two of tiles.
constexpr Size map_size(unsigned flags) {
  switch (flags >> 8 & 0xF) {
  case 0x2:
    return {4, 4};
  case 0x6:
    return {6, 5};
  case 0xA:
    return {7, 5};
  case 0xC:
    return {6, 6};
  default:
    return {5, 5};
  }
}

constexpr int signed_bits(unsigned value, int bits) {
  const int sign = 1 << (bits - 1);
  return static_cast<int>(value & ((1U << bits) - 1)) - ((value & static_cast<unsigned>(sign)) != 0 ? 2 * sign : 0);
}
constexpr int signed_word(std::uint16_t value) { return static_cast<std::int16_t>(value); }

constexpr std::uint32_t shown_color(std::uint16_t color) {
  const auto widen = [](unsigned five) { return five << 3 | five >> 2; };
  return kBlack | widen(color & 31U) << 16 | widen(color >> 5 & 31U) << 8 | widen(color >> 10 & 31U);
}

} // namespace

void Um6618::power_on() {
  registers_.fill(0);
  colors_.fill(0);
  memory_.fill(0);
  pixels_.fill(kBlack);
  line_ = 0;
  odd_frame_ = wide_ = low_ = had_mask_ = has_mask_ = false;
  begin_picture();
}

const std::uint32_t* Um6618::pixels() const {
  constexpr std::ptrdiff_t kBorder = (kMaxHeight - kLow) / 2;
  return pixels_.data() + (low_ ? kBorder * kMaxWidth : 0);
}

std::uint16_t Um6618::read(unsigned index, int clocks) const {
  constexpr int kSlowDot = 10;
  constexpr int kFastDot = 8;
  constexpr int kFastDots = 390; // the 320 and 70 of the blanking, after which the dots are slow
  switch (index % kRegisters) {
  case kStatus:
    return static_cast<std::uint16_t>((line_ >= kMaxHeight ? 0x8000 : 0) | (odd_frame_ ? 2 : 0));
  case kLine:
    return static_cast<std::uint16_t>(line_);
  case kColumn:
    if (!wide_line()) {
      return static_cast<std::uint16_t>(clocks / kSlowDot);
    }
    return static_cast<std::uint16_t>(
        clocks < kFastDots * kFastDot ? clocks / kFastDot : kFastDots + (clocks - kFastDots * kFastDot) / kSlowDot);
  default:
    return registers_[index % kRegisters];
  }
}

void Um6618::begin_line(int line) {
  line_ = line;
  if (line >= kMaxHeight) {
    return;
  }
  if (line == 0) {
    odd_frame_ = !odd_frame_;
    had_mask_ = has_mask_;
    has_mask_ = false;
    begin_picture();
  } else {
    step_turned(line);
  }
  const unsigned mode = registers_[kMode];
  for (int which = 0; which < kTilemaps; ++which) {
    layers_[static_cast<std::size_t>(which)].shown = (mode & (0x80U >> which)) != 0;
    if ((mode & (0x80U >> which)) != 0) {
      draw_tilemap(which, line);
    }
  }
  layers_[kTurned].shown = (mode & 0x04) != 0;
  if ((mode & 0x04) != 0) {
    draw_turned(line);
  }
  for (int which = 0; which < kWindows; ++which) {
    draw_window(which, line);
  }
  if ((mode & 0x08) != 0) {
    draw_sprites(line);
  }
  std::uint32_t* const out = &pixels_[static_cast<std::size_t>(line) * kMaxWidth];
  mix(out);
  std::fill(out + line_width(), out + kMaxWidth, kBlack);
}

void Um6618::begin_picture() {
  wide_ = wide_line();
  low_ = (registers_[kMode] & 0x0200) != 0;
  turned_ = {};
  turned_shown_ = {};
  turned_origin_ =
      signed_bits(static_cast<unsigned>(registers_[kTurnedLayer + 2]) << 16 | registers_[kTurnedLayer + 3], 24);
}

// ---- the tiles ----
std::uint8_t Um6618::byte(std::uint32_t at) const {
  const std::uint16_t both = word(at >> 1);
  return static_cast<std::uint8_t>((at & 1) != 0 ? both & 0xFF : both >> 8);
}
// A tile's dot, with the highest bits first.
unsigned Um6618::tile_dot(int bits, std::uint32_t tile, int x, int y) const {
  const auto across = static_cast<std::uint32_t>(x * bits);
  const std::uint32_t at = (tile * 8 + static_cast<std::uint32_t>(y)) * static_cast<std::uint32_t>(bits) + across / 8;
  return byte(at) >> (8U - static_cast<unsigned>(bits) - across % 8) & ((1U << bits) - 1);
}

void Um6618::draw_tilemap(int which, int line) {
  const std::uint16_t* const own = &registers_[kTilemap + static_cast<unsigned>(which) * 0x10];
  const unsigned flags = own[0];
  const unsigned modes = own[1];
  Layer& layer = layers_[static_cast<std::size_t>(which)];
  layer.priority = static_cast<int>(flags >> 13);
  layer.adds = (flags & 0x40) != 0;
  Line& out = lines_[static_cast<std::size_t>(which)];
  out.fill({});

  const Size size = map_size(flags);
  const int width = 8 << size.x;
  const int height = 8 << size.y;
  const bool wraps = (flags & 0x20) != 0;
  const Size mosaic = mosaic_of(flags >> 2);
  int scroll_x = signed_bits(own[2], 11);
  int scroll_y = signed_bits(own[3], 12);
  if ((flags & 2) != 0) {
    scroll_x ^= width - 1;
  }
  if ((flags & 1) != 0) {
    scroll_y ^= height - 1;
  }
  if (!wraps && (line + scroll_y < 0 || line + scroll_y >= height)) {
    return;
  }
  const auto row = static_cast<std::uint32_t>(line);
  int y = (line & -mosaic.y) + scroll_y;
  if ((modes & 0x0800) != 0) { // each line says which it shows
    y = signed_word(word(own[7] * 2U + row)) + scroll_y;
  }
  y &= height - 1;
  if ((modes & 0x4000) != 0) { // and how far it is moved
    scroll_x += signed_word(word(own[6] * 2U + ((modes & 0x0100) != 0 ? row : 0)));
  }

  constexpr std::array<int, 8> kFirstDepths = {2, 4, 8, 4, 8, 8, 8, 8};
  constexpr std::array<int, 8> kSecondDepths = {2, 4, 4, 4, 2, 2, 2, 2};
  const unsigned depths = registers_[kDepths] & 7U;
  const int bits = which == 0 ? kFirstDepths[depths] : which == 1 ? kSecondDepths[depths] : 2;
  // 16K for each step, whatever the depth
  const std::uint32_t first_tile = (own[5] >> 12 & 7U) * (0x4000U / static_cast<unsigned>(8 * bits));
  const bool split = (modes & 0x0200) != 0; // bit 15 of the map tells who goes before sprites, not a colour
  const std::uint32_t map = own[4] * 2U + (static_cast<std::uint32_t>(y >> 3) << size.x);

  const int last = line_width();
  for (int x = 0; x < last; ++x) {
    if (!wraps && (x + scroll_x < 0 || x + scroll_x >= width)) {
      continue;
    }
    const int from = ((x & -mosaic.x) + scroll_x) & (width - 1);
    const unsigned entry = word(map + static_cast<std::uint32_t>(from >> 3));
    const unsigned dot = tile_dot(bits, first_tile + (entry & 0x3FF), (from & 7) ^ ((entry & 0x800) != 0 ? 7 : 0),
                                  (y & 7) ^ ((entry & 0x400) != 0 ? 7 : 0));
    if (dot != 0) {
      const unsigned palette = bits == 8 ? 0 : (entry >> 12 | (split ? 8U : 0U)) << 4;
      out[static_cast<std::size_t>(x)] = {static_cast<std::uint8_t>(palette | dot), true,
                                          split && (entry & 0x8000) == 0};
    }
  }
}

// ---- the layer that turns ----
void Um6618::step_turned(int line) {
  turned_[0] += signed_word(registers_[kTurnedLayer + 7]);
  turned_[1] += signed_word(registers_[kTurnedLayer + 9]);
  if ((line & (mosaic_of(registers_[kTurnedLayer] >> 2U).y - 1)) == 0) {
    turned_shown_ = turned_;
  }
}

void Um6618::draw_turned(int line) {
  const std::uint16_t* const own = &registers_[kTurnedLayer];
  const unsigned flags = own[0];
  const unsigned modes = own[1];
  Layer& layer = layers_[kTurned];
  layer.priority = static_cast<int>(flags >> 13);
  layer.adds = (flags & 0x40) != 0;
  Line& out = lines_[kTurned];
  out.fill({});

  constexpr std::array<int, 4> kBits = {1, 2, 4, 8};
  const int bits = kBits[flags & 3];
  const bool bitmap = bits == 8 && (registers_[kDepths] >> 3 & 3) == 1;
  Size size = map_size(flags);
  if ((flags >> 8 & 0xF) == 0 && !bitmap && bits != 1) {
    size = {3, 3};
  }
  const int width = 8 << size.x;
  const int height = 8 << size.y;
  const bool wraps = (flags & 0x20) != 0;
  const Size mosaic = mosaic_of(flags >> 2);

  // The coordinates have eight bits after the point, and go round at 32.
  const bool tables = (modes & 0x4000) != 0;
  const auto row = static_cast<std::uint32_t>(line);
  const auto pair = [&](std::uint32_t at) { return static_cast<std::uint32_t>(word(at)) << 16 | word(at + 1); };
  std::uint32_t x_at = static_cast<std::uint32_t>(
      tables ? turned_origin_ : signed_bits(static_cast<unsigned>(own[2]) << 16 | own[3], 24));
  auto y_at = static_cast<std::uint32_t>(signed_bits(static_cast<unsigned>(own[4]) << 16 | own[5], 24));
  int step_x = signed_word(own[6]);
  const int step_y = signed_word(own[8]);
  if (tables) {
    if ((modes & 0x40) != 0) {
      step_x = signed_word(word(own[12] * 2U + row));
      if (step_x == 0) {
        return;
      }
    }
    if ((modes & 0x0100) != 0 || bitmap || bits == 1) {
      x_at += pair(own[13] * 2U + row * 2);
    } else {
      x_at += static_cast<std::uint32_t>(signed_word(word(own[13] * 2U)) * 256);
    }
  }
  x_at += static_cast<std::uint32_t>(turned_shown_[0]);
  y_at += (modes & 0x8000) != 0 ? pair(own[15] * 2U + row * 2) : static_cast<std::uint32_t>(turned_shown_[1]);

  const std::uint32_t first_tile = (own[11] >> 12U) * (0x4000U / static_cast<unsigned>(8 * bits));
  const bool split = (modes & 0x0200) != 0;
  std::uint32_t from_x = 0;
  std::uint32_t from_y = 0;
  const int last = line_width();
  for (int column = 0; column < last; ++column) {
    if ((column & (mosaic.x - 1)) == 0) {
      from_x = x_at >> 8;
      from_y = y_at >> 8;
    }
    x_at += static_cast<std::uint32_t>(step_x);
    y_at += static_cast<std::uint32_t>(step_y);
    if (!wraps && (from_x >= static_cast<std::uint32_t>(width) || from_y >= static_cast<std::uint32_t>(height))) {
      continue;
    }
    const int x = static_cast<int>(from_x & static_cast<std::uint32_t>(width - 1));
    const int y = static_cast<int>(from_y & static_cast<std::uint32_t>(height - 1));
    unsigned color = 0;
    bool covers = false;
    if (bitmap) {
      color = byte(own[11] * 4U + static_cast<std::uint32_t>(y * width + x));
    } else if (bits == 1) {
      // The console's own title is one tile of 64 by 64 dots, over and over.
      constexpr std::uint32_t kTitle = 0x4400;
      color = byte(kTitle + static_cast<std::uint32_t>((y & 63) * 8 + (x >> 3 & 7))) >> (7 - (x & 7)) & 1U;
    } else {
      const unsigned entry =
          word(own[10] * 2U + (static_cast<std::uint32_t>(y >> 3) << size.x) + static_cast<std::uint32_t>(x >> 3));
      color = tile_dot(bits, first_tile + (entry & 0x3FF), (x & 7) ^ ((entry & 0x800) != 0 ? 7 : 0),
                       (y & 7) ^ ((entry & 0x400) != 0 ? 7 : 0));
      if (color != 0 && bits != 8) {
        color |= (entry >> 12 | (split ? 8U : 0U)) << 4;
      }
      covers = split && (entry & 0x8000) == 0;
    }
    if (color != 0) {
      out[static_cast<std::size_t>(column)] = {static_cast<std::uint8_t>(color), true, covers};
    }
  }
}

// ---- the sprites ----
// Four words each:
//   0  the height's scale in bits 15 to 13, the height in 12 to 9, Y
//   1  the tiles' bank in bits 15 to 12, turned round in 11 and 10, what it does in 9 and 8, mosaic, the width
//   2  the width's scale in bits 15 to 11, the priority in 10 and 9, X
//   3  the map of its tiles, or with bit 15 its one tile
void Um6618::draw_sprites(int line) {
  constexpr unsigned kMost = 128;
  sprites_.fill({});
  const unsigned count = std::min((registers_[kSpriteCount] & 0x7FFFU) + 1, kMost);
  for (unsigned index = 0; index < count; ++index) {
    draw_sprite(registers_[kSpriteList] * 2U + index * 4, line);
  }
}

void Um6618::draw_sprite(std::uint32_t entry, int line) {
  constexpr std::array<int, 16> kHeights = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 16, 20, 22, 24, 26};
  constexpr int kLargest = 256;
  constexpr int kPlane = 512;
  const unsigned map = word(entry + 3);
  if (map == 0) {
    return;
  }
  const unsigned place = word(entry);
  const unsigned kind = word(entry + 1);
  const unsigned across = word(entry + 2);
  const int rows = kHeights[place >> 9 & 0xF];
  const int columns = 1 << (kind & 7);
  const bool single = (map & 0x8000) != 0 || (columns == 1 && rows == 1);
  const int source_width = single ? 8 : columns * 8;
  const int source_height = single ? 8 : rows * 8;
  // From three times its height to two sevenths of it, and from six times its width to three sixteenths
  const int shrink_y = static_cast<int>(place >> 13);
  const int height =
      std::clamp(shrink_y == 0 ? source_height * 3 : (2 * source_height + shrink_y - 1) / shrink_y, 1, kLargest);
  const int shrink_x = static_cast<int>(across >> 11) + 1;
  const int width = std::clamp((6 * source_width + shrink_x - 1) / shrink_x, 1, kLargest);
  int top = static_cast<int>(place & 0x1FF);
  if (top >= 0x180) {
    top -= kPlane;
  }
  if (line < top || line >= top + height) {
    return;
  }

  const Size mosaic = mosaic_of(kind >> 3);
  int y = ((line - top) & -mosaic.y) * source_height / height;
  if ((kind & 0x400) != 0) {
    y = source_height - 1 - y;
  }
  enum : unsigned { kPlain, kMixing, kMasking, kMaskingWithPriority };
  const unsigned purpose = kind >> 8 & 3;
  const auto priority = static_cast<std::uint8_t>(across >> 9 & 3);
  const int bits = (registers_[kSpriteDepth] & 1) != 0 ? 8 : 4;
  const unsigned bank = kind >> 12;
  const std::uint32_t first_tile = bank * (0x4000U / static_cast<unsigned>(8 * bits));
  const int last = line_width();
  for (int column = 0; column < width; ++column) {
    const int at = (static_cast<int>(across & 0x1FF) + column) % kPlane;
    if (at >= last) {
      continue;
    }
    int x = (column & -mosaic.x) * source_width / width;
    if ((kind & 0x800) != 0) {
      x = source_width - 1 - x;
    }
    const unsigned tile = single ? map
                                 : word((map & 0x7FFF) * 2U + static_cast<std::uint32_t>((y >> 3) * columns) +
                                        static_cast<std::uint32_t>(x >> 3));
    if (tile == 0 && (bits == 4 || bank == 0)) {
      continue;
    }
    unsigned color = tile_dot(bits, first_tile + (tile & 0x3FF), (x & 7) ^ ((tile & 0x800) != 0 ? 7 : 0),
                              (y & 7) ^ ((tile & 0x400) != 0 ? 7 : 0));
    if (color == 0) {
      continue;
    }
    if (bits == 4) {
      color |= tile >> 12 << 4;
    }
    SpriteDot& dot = sprites_[static_cast<std::size_t>(at)];
    if (purpose >= kMasking) {
      dot.masked = true;
      has_mask_ = true;
      if (purpose == kMaskingWithPriority) {
        dot.priority = priority;
      }
    } else if (dot.color == 0 || priority <= dot.priority) { // the later one in the list wins a draw
      if (purpose == kMixing) {
        dot.under = dot.color;
      }
      dot.color = static_cast<std::uint8_t>(color);
      dot.priority = priority;
      dot.mixes = purpose == kMixing;
    }
  }
}

// ---- the windows ----
void Um6618::draw_window(int which, int line) {
  const std::uint16_t* const own = &registers_[kWindow + static_cast<unsigned>(which) * 4];
  const unsigned control = own[0];
  const auto index = static_cast<std::size_t>(kLayers + which);
  Layer& layer = layers_[index];
  layer.shown = which == 0 ? (registers_[kMode] & 2) != 0 : (registers_[kMode] & 1) != 0 && control != 0;
  if (!layer.shown) {
    return;
  }
  layer.priority = static_cast<int>(control >> 13 & 3);
  layer.adds = (control & 0x400) != 0;
  constexpr int kScrollBits = 10;
  int row = 0;
  if ((control & 0x100) != 0) { // an edge for each line
    row = line + (which == 0 ? signed_bits(own[3], kScrollBits) : 0);
  }
  const std::uint32_t at = (own[1] + static_cast<std::uint32_t>(row)) * 2U;
  const int scroll = signed_bits(own[2], kScrollBits);
  const int left = signed_word(word(at)) + scroll;
  const int right = signed_word(word(at + 1)) + scroll;
  const bool outside = (control & 0x800) != 0;
  Line& out = lines_[index];
  for (int x = 0; x < kMaxWidth; ++x) {
    out[static_cast<std::size_t>(x)] = {static_cast<std::uint8_t>(control & 0xFF), (x >= left && x < right) != outside,
                                        true};
  }
}

// ---- the mixer ----
// Priority 0 is in front, and of the same the first. A layer that adds lets the one behind it through, and the numbers
// of their colours are added.
void Um6618::mix(std::uint32_t* out) const {
  std::array<std::size_t, kMixed> order{};
  std::size_t shown = 0;
  for (int priority = 0; priority < 8; ++priority) {
    for (std::size_t index = 0; index < kMixed; ++index) {
      if (layers_[index].shown && layers_[index].priority == priority) {
        order[shown++] = index;
      }
    }
  }
  const bool sprites = (registers_[kMode] & 0x08) != 0;

  const int last = line_width();
  for (std::size_t x = 0; x < static_cast<std::size_t>(last); ++x) {
    // What is there, from the front
    std::array<std::size_t, kMixed> there{};
    std::size_t count = 0;
    for (std::size_t place = 0; place < shown; ++place) {
      const std::size_t index = order[place];
      const Dot& dot = lines_[index][x];
      if (!dot.solid) {
        continue;
      }
      // Tilemaps of one priority hide each other, unless only the later covers sprites; and so do windows.
      const bool window = index >= kLayers;
      bool hidden = false;
      if (index != kTurned) {
        for (std::size_t before = 0; before < count; ++before) {
          const std::size_t other = there[before];
          if (layers_[other].priority == layers_[index].priority && other != kTurned && (other >= kLayers) == window &&
              (window || lines_[other][x].covers || !dot.covers)) {
            hidden = true;
          }
        }
      }
      if (!hidden) {
        there[count++] = index;
      }
    }

    // Their sum, down to the first that doesn't add
    std::size_t end = 0;
    while (end < count && layers_[there[end]].adds) {
      ++end;
    }
    end = std::min(end + 1, count);
    const auto sum_of = [&](std::size_t places) {
      unsigned sum = 0;
      for (std::size_t place = 0; place < places; ++place) {
        sum += lines_[there[place]][x].color;
      }
      return sum;
    };
    const SpriteDot sprite = sprites ? sprites_[x] : SpriteDot{};
    unsigned color = 0;
    if (sprite.color == 0) {
      color = sum_of(end);
    } else {
      // How many there are down to the last before the sprite, and whether the last of all covers it
      std::size_t before = 0;
      bool covered = false;
      for (std::size_t place = 0; place < count; ++place) {
        const Layer& layer = layers_[there[place]];
        if (layer.priority < sprite.priority ||
            (layer.priority == sprite.priority && there[place] >= kLayers && layer.adds)) {
          before = place + 1;
        } else {
          covered = layer.priority == sprite.priority && lines_[there[place]][x].covers;
        }
      }
      const bool in_front = count == 0 || sprite.priority < layers_[there[0]].priority ||
                            (sprite.priority == layers_[there[0]].priority && !lines_[there[0]][x].covers);
      const bool shines_through =
          !covered && before != 0 && layers_[there[before - 1]].adds && (before < end || layers_[there[end - 1]].adds);
      color = shines_through ? sum_of(before) + sprite.color : sum_of(end);
      if (in_front) {
        if (!sprite.mixes || (had_mask_ && sprite.masked)) {
          color = sprite.color;
        } else if (!had_mask_) { // it takes the last four bits' sum
          const unsigned under = sprite.under != 0 ? sprite.under : color;
          color = (sprite.color & 0xF0U) + ((sprite.color + under) & 0x0FU);
        }
      }
    }
    out[x] = shown_color(colors_[color & 0xFF]);
  }
}

void Um6618::sync_state(emu::StateArchive& archive) {
  archive.section("um6618", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync_array("colors", std::span(colors_));
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("pixels", std::span(pixels_));
    archive.sync("line", line_);
    archive.sync("odd_frame", odd_frame_);
    archive.sync("wide", wide_);
    archive.sync("low", low_);
    archive.sync("turned_origin", turned_origin_);
    archive.sync_array("turned", std::span(turned_));
    archive.sync_array("turned_shown", std::span(turned_shown_));
    archive.sync("had_mask", had_mask_);
    archive.sync("has_mask", has_mask_);
  });
}

} // namespace vitrine::devices

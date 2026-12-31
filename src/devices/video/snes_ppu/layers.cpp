// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/ppu/{background,mode7,mosaic,object,window,dac}.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/video/snes_ppu/snes_ppu.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr bool bit(unsigned value, unsigned number) { return (value >> number & 1U) != 0; }

// A row of a character is a byte for each bit of its dots. This gives each of a byte's bits a byte of its own, the left
// dot lowest.
constexpr std::array<std::uint64_t, 256> make_spread(bool mirrored) {
  std::array<std::uint64_t, 256> spread{};
  for (unsigned byte = 0; byte < spread.size(); ++byte) {
    for (unsigned dot = 0; dot < 8; ++dot) {
      spread[byte] |= std::uint64_t{byte >> (mirrored ? dot : 7 - dot) & 1U} << dot * 8;
    }
  }
  return spread;
}
constexpr std::array<std::array<std::uint64_t, 256>, 2> kSpread = {make_spread(false), make_spread(true)};

constexpr int sign13(unsigned value) { return static_cast<int>((value & 0x1FFFU) ^ 0x1000U) - 0x1000; }

} // namespace

// ---- the mosaic ----

bool SnesPpu::any_mosaic() const {
  return std::ranges::any_of(layers_, [](const Layer& layer) { return layer.mosaic; });
}

void SnesPpu::step_mosaic() {
  const auto size = static_cast<std::uint8_t>(any_mosaic() ? mosaic_size_ : 0);
  if (beam_.line() == 1) {
    mosaic_line_ = static_cast<std::uint8_t>(size != 0 ? size + 1 : 0);
  }
  if (mosaic_line_ != 0 && --mosaic_line_ == 0) {
    mosaic_line_ = size;
  }
}

// ---- layers of characters ----

void SnesPpu::fetch_name(std::size_t index, int clock) {
  Layer& layer = layers_[index];
  const unsigned half = half_dots() ? 1 : 0;
  const unsigned doubled = half != 0 && interlace_ ? 1 : 0;
  const auto line = static_cast<unsigned>(beam_.line());
  unsigned y = line << doubled;
  if (layer.mosaic) {
    y -= static_cast<unsigned>(mosaic_row()) << doubled;
  } else if (doubled != 0 && beam_.field()) {
    y |= 1;
  }
  const unsigned scroll_across = unsigned{layer.across} << half;
  const unsigned scroll_down = layer.down;
  const bool has_offsets = mode_ == 2 || mode_ == 4 || mode_ == 6;
  const auto place = static_cast<unsigned>(clock >> 5);

  for (unsigned part = 0; part <= half; ++part) {
    const unsigned x = (place << (3 + half)) + part * 8;
    unsigned across = x + scroll_across;
    unsigned down = y + scroll_down;
    if (has_offsets) {
      const unsigned first = layers_[2].offset_across;
      const unsigned second = layers_[2].offset_down;
      const unsigned valid = 13 + static_cast<unsigned>(index);
      const bool only_one = mode_ == 4; // its highest bit says which
      if (bit(first, valid)) {
        if (only_one && bit(first, 15)) {
          down = y + first;
        } else {
          across = x + (first & ~7U) + (scroll_across & 7);
        }
      }
      if (!only_one && bit(second, valid)) {
        down = y + second;
      }
    }

    const unsigned width = 256U << half << (layer.large ? 1 : 0);
    across &= (width << (layer.size & 1)) - 1;
    down &= (width << (layer.size >> 1)) - 1;
    const unsigned rows = layer.large ? 4 : 3; // as powers of two
    const unsigned columns = half != 0 ? 4 : rows;
    const unsigned column = across >> columns;
    const unsigned row = down >> rows;
    unsigned address = layer.map + (column & 31) + ((row & 31) << 5);
    if ((column & 0x20) != 0 && bit(layer.size, 0)) {
      address += 0x400;
    }
    if ((row & 0x20) != 0 && bit(layer.size, 1)) {
      address += bit(layer.size, 0) ? 0x800 : 0x400;
    }
    const unsigned name = memory_[address % kVideoWords];

    Tile& tile = layer.tiles[(place << half) + part];
    tile.group = static_cast<std::uint8_t>(name >> 10 & 7);
    tile.priority = layer.priorities[name >> 13 & 1];
    tile.mirrored = bit(name, 14);
    const bool upside_down = bit(name, 15);
    unsigned character = name & 0x3FF;
    if (columns == 4 && bit(across, 3) != tile.mirrored) {
      character += 1;
    }
    if (rows == 4 && bit(down, 3) != upside_down) {
      character += 16;
    }
    if (upside_down) {
      down ^= 7;
    }
    const auto depth = static_cast<unsigned>(layer.depth);
    tile.address = static_cast<std::uint16_t>(
        ((((character & 0x3FF) << (3 + depth)) + layer.characters) & (kVideoWords - 1)) + (down & 7));
    tile.color = static_cast<std::uint8_t>((mode_ == 0 ? static_cast<unsigned>(index) << 5 : 0U) +
                                           (unsigned{tile.group} << (2U << depth)));
  }
}

// Modes 2, 4 and 6: the third layer's names move the columns of the others.
void SnesPpu::fetch_offset(int row, int clock) {
  Layer& layer = layers_[2];
  const unsigned across = (static_cast<unsigned>(clock >> 5) << 3) + (layer.across & ~7U);
  const unsigned down = static_cast<unsigned>(row) + layer.down;
  const unsigned rows = layer.large ? 4 : 3;
  const unsigned column = across >> (half_dots() ? 3 : rows);
  const unsigned line = down >> rows;
  unsigned address = layer.map + (column & 31) + ((line & 31) << 5);
  if ((column & 0x20) != 0 && bit(layer.size, 0)) {
    address += 0x400;
  }
  if ((line & 0x20) != 0 && bit(layer.size, 1)) {
    address += bit(layer.size, 0) ? 0x800 : 0x400;
  }
  (row == 0 ? layer.offset_across : layer.offset_down) = memory_[address % kVideoWords];
}

void SnesPpu::fetch_characters(std::size_t index, unsigned plane, int clock, bool second) {
  const unsigned number = (static_cast<unsigned>(clock >> 5) << (half_dots() ? 1 : 0)) + (second ? 1 : 0);
  Tile& tile = layers_[index].tiles[number];
  const unsigned data = memory_[(tile.address + plane * 8) % kVideoWords];
  const auto& spread = kSpread[tile.mirrored ? 1 : 0];
  constexpr std::uint64_t kTwoBits = 0x0303030303030303;
  const unsigned shift = plane * 2;
  tile.dots = (tile.dots & ~(kTwoBits << shift)) | (spread[data & 0xFF] | spread[data >> 8] << 1) << shift;
}

// The columns that are already past the picture's edge go.
void SnesPpu::begin_dots() {
  for (Layer& layer : layers_) {
    layer.tiles[0].dots >>= (layer.dot & 7) * 8;
  }
}

// One dot, or the half before one.
void SnesPpu::run_dot(bool half, int x) {
  const bool first = half || !half_dots();
  for (std::size_t layer = 0; layer < used_layers_; ++layer) {
    if (first) {
      layers_[layer].out = {};
    }
    run_layer(layer, half ? kSub : kMain, x);
  }
  if (half) {
    return;
  }
  object_out_ = {};
  for (const Screen screen : {kMain, kSub}) {
    if (object_on_[screen]) {
      object_out_[screen] = object_dots_[static_cast<std::size_t>(x)];
    }
  }
  run_windows(x);
  add_screens(x);
}

void SnesPpu::run_layer(std::size_t index, Screen screen, int x) {
  Layer& layer = layers_[index];
  const bool half = half_dots();
  if (layer.depth == Depth::None) {
    return;
  }
  if (layer.depth == Depth::Turned) {
    run_turned(index);
    return;
  }

  Tile& tile = layer.tiles[layer.at];
  constexpr std::array<unsigned, 3> kMasks = {0x03, 0x0F, 0xFF};
  const unsigned color = static_cast<unsigned>(tile.dots) & kMasks[static_cast<std::size_t>(layer.depth)];
  tile.dots >>= 8;
  Pixel pixel{tile.priority, static_cast<std::uint8_t>(color != 0 ? tile.color + color : 0), tile.group};
  layer.dot = (layer.dot + 1) & 7;
  if (layer.dot == 0 && layer.at + 1U < layer.tiles.size()) {
    ++layer.at;
  }

  const bool first_of_dot = !half || screen == kSub;
  if (first_of_dot && (x == 0 || --layer.mosaic_left == 0)) {
    layer.mosaic_left = mosaic_size_;
    layer.mosaic_pixel = pixel;
  } else if (layer.mosaic) {
    pixel = layer.mosaic_pixel;
  }
  if (pixel.color == 0) {
    return;
  }
  for (const Screen shown : {kMain, kSub}) {
    if ((!half || screen == shown) && layer.shown[shown]) {
      layer.out[shown] = pixel;
    }
  }
}

// Mode 7: one large map, turned and scaled by a matrix that may be another for each line.
SnesPpu::TurnedLine SnesPpu::turned_line() const {
  const auto part = [](std::uint16_t value) { return int{static_cast<std::int16_t>(value)}; };
  const auto clip = [](int value) { return (value & 0x2000) != 0 ? value | ~1023 : value & 1023; };
  const int a = part(turned_a_);
  const int b = part(turned_b_);
  const int c = part(turned_c_);
  const int d = part(turned_d_);
  const int center_x = sign13(turned_x_);
  const int center_y = sign13(turned_y_);

  int y = beam_.line();
  if (layers_[0].mosaic) { // for both layers
    y -= mosaic_row();
  }
  if (turned_upside_down_) {
    y = 255 - y;
  }

  const int across = clip(sign13(turned_across_) - center_x);
  const int down = clip(sign13(turned_down_) - center_y);
  return {(a * across & ~63) + (b * down & ~63) + (b * y & ~63) + center_x * 256,
          (c * across & ~63) + (d * down & ~63) + (d * y & ~63) + center_y * 256, a, c};
}

SnesPpu::Pixel SnesPpu::turned_pixel(std::size_t index, const TurnedLine& line, int x) const {
  const Layer& layer = layers_[index];
  if (turned_mirrored_) {
    x = 255 - x;
  }
  const int map_x = (line.x + line.step_x * x) >> 8;
  const int map_y = (line.y + line.step_y * x) >> 8;
  const bool outside = ((map_x | map_y) & ~1023) != 0;
  const auto name_at = static_cast<std::size_t>((map_y >> 3 & 127) << 7 | (map_x >> 3 & 127));
  const unsigned name = turned_outside_ == 3 && outside ? 0U : memory_[name_at] & 0xFFU;
  const std::size_t dot_at = name << 6 | static_cast<unsigned>((map_y & 7) << 3 | (map_x & 7));
  unsigned color = turned_outside_ == 2 && outside ? 0U : unsigned{memory_[dot_at]} >> 8;

  std::uint8_t priority = layer.priorities[0];
  if (index == 1) {
    priority = layer.priorities[color >> 7];
    color &= 0x7F;
  }
  if (color == 0) {
    return {};
  }
  return {priority, static_cast<std::uint8_t>(color), 0};
}

void SnesPpu::run_turned(std::size_t index) {
  Layer& layer = layers_[index];
  const Pixel pixel = turned_pixel(index, turned_line(), layer.mosaic_dot);
  if (!layer.mosaic) {
    ++layer.mosaic_dot;
  } else if (--layer.mosaic_left == 0) {
    layer.mosaic_left = mosaic_size_;
    layer.mosaic_dot = static_cast<std::uint16_t>(layer.mosaic_dot + mosaic_size_);
  }
  if (pixel.color == 0) {
    return;
  }
  for (const Screen screen : {kMain, kSub}) {
    if (layer.shown[screen]) {
      layer.out[screen] = pixel;
    }
  }
}

// ---- the objects ----

SnesPpu::Object SnesPpu::object(unsigned index) const {
  struct Size {
    std::uint8_t width;
    std::uint8_t height;
  };
  constexpr std::array<std::array<Size, 8>, 2> kSizes = {
      {{{{8, 8}, {8, 8}, {8, 8}, {16, 16}, {16, 16}, {32, 32}, {16, 32}, {16, 32}}},
       {{{16, 16}, {32, 32}, {64, 64}, {32, 32}, {64, 64}, {64, 64}, {32, 64}, {32, 32}}}}};
  constexpr unsigned kFirstTall = 6;
  const unsigned rest = unsigned{objects_[0x200 + index / 4]} >> index % 4 * 2;
  const bool large = bit(rest, 1);
  Size size = kSizes[large ? 1 : 0][object_size_];
  if (!large && object_interlaced_ && object_size_ >= kFirstTall) {
    size.height = 16;
  }
  const std::uint8_t* const bytes = objects_.data() + std::size_t{index} * 4;
  return {static_cast<int>(bytes[0] | (rest & 1) << 8), bytes[1], size.width, size.height, bytes[2], bytes[3]};
}

void SnesPpu::reset_object_address() {
  object_address_ = object_base_;
  set_first_object();
}
void SnesPpu::set_first_object() {
  first_object_ = object_rotation_ ? static_cast<std::uint8_t>(object_address_ >> 2 & 0x7F) : std::uint8_t{0};
}

void SnesPpu::begin_object_line() {
  line_first_object_ = first_object_;
  object_line_ ^= 1;
  draw_objects();
  ObjectLine& line = object_lines_[object_line_];
  line.objects = line.tiles = 0;
  fetch_object_ = kMostObjects - 1;
  fetch_column_ = 0;
  fetch_second_ = false;
  fetch_clock_ = kFirstFetch;
  if (beam_.line() == end_line() && !blank_) {
    reset_object_address();
  }
}

// One of the 128 every eight clocks, for the line after this one.
void SnesPpu::find_object(unsigned index) {
  ObjectLine& line = object_lines_[object_line_];
  if (blank_ || beam_.line() >= end_line() - 1 || line.objects > kMostObjects) {
    return;
  }
  const unsigned number = (line_first_object_ + index) & 0x7F;
  const Object found = object(number);
  const int height = found.height >> (object_interlaced_ ? 1 : 0);
  if ((found.x > 256 && found.x + found.width - 1 < 512) || ((beam_.line() - found.y) & 0xFF) >= height) {
    return;
  }
  object_shown_ = static_cast<std::uint8_t>(number);
  if (line.objects < kMostObjects) {
    line.found[static_cast<std::size_t>(line.objects)] = object_shown_;
  }
  ++line.objects;
}

// The last found comes first. Two words of four clocks each for eight dots, up to 34 times.
void SnesPpu::fetch_objects() {
  ObjectLine& line = object_lines_[object_line_];
  fetch_object_ = std::min(fetch_object_, std::min(line.objects, kMostObjects) - 1);
  while (fetch_object_ >= 0) {
    if (fetch_column_ == 0 && !fetch_second_ && (blank_ || beam_.line() >= end_line() - 1)) {
      --fetch_object_;
      fetch_clock_ = beam_.clock() + 8;
      return;
    }
    object_shown_ = line.found[static_cast<std::size_t>(fetch_object_)];
    const Object shown = object(object_shown_);
    const int columns = shown.width / 8;
    const int x = (shown.x + fetch_column_ * 8) & 511;
    if (!fetch_second_) {
      if (fetch_column_ >= columns || line.tiles > kMostTiles) {
        --fetch_object_;
        fetch_column_ = 0;
        continue;
      }
      if (shown.x != 256 && x >= 256 && x + 7 < 512) {
        ++fetch_column_;
        continue;
      }
      if (++line.tiles > kMostTiles) {
        continue;
      }
    }

    const bool mirrored = bit(shown.attributes, 6);
    const bool upside_down = bit(shown.attributes, 7);
    int y = (beam_.line() - shown.y) & 0xFF;
    if (object_interlaced_) {
      y *= 2;
    }
    if (upside_down) {
      // A tall one is two squares, each turned over by itself.
      y = shown.width == shown.height || y < shown.width ? shown.width - 1 - y : 3 * shown.width - 1 - y;
    }
    if (object_interlaced_ && beam_.field()) {
      y += upside_down ? -1 : 1;
    }
    y &= 0xFF;

    const auto column = static_cast<unsigned>(mirrored ? columns - 1 - fetch_column_ : fetch_column_);
    const unsigned second_table = bit(shown.attributes, 0) ? (1U + object_gap_) << 12 : 0U;
    const unsigned name =
        ((shown.character + (static_cast<unsigned>(y >> 3) << 4)) & 0xF0) | ((shown.character + column) & 0x0F);
    const unsigned address = object_characters_ + second_table + (name << 4) + static_cast<unsigned>(y & 7);
    const std::uint32_t data = blank_ ? 0U : memory_[(address + (fetch_second_ ? 8 : 0)) % kVideoWords];
    ObjectTile& tile = line.fetched[static_cast<std::size_t>(line.tiles - 1)];
    if (!fetch_second_) {
      tile = {static_cast<std::uint16_t>(x), static_cast<std::uint8_t>(shown.attributes >> 4 & 3),
              static_cast<std::uint8_t>(128 + ((shown.attributes >> 1 & 7) << 4)), mirrored, data};
    } else {
      tile.data |= data << 16;
      ++fetch_column_;
    }
    fetch_second_ = !fetch_second_;
    fetch_clock_ = beam_.clock() + 4;
    return;
  }
  too_many_objects_ |= line.objects > kMostObjects;
  too_many_tiles_ |= line.tiles > kMostTiles;
}

// The dots of the objects that were fetched during the line before. The later fetched covers the earlier.
void SnesPpu::draw_objects() {
  object_dots_ = {};
  const ObjectLine& line = object_lines_[object_line_ ^ 1];
  objects_there_ = line.tiles > 0;
  const auto tiles = static_cast<std::size_t>(std::min(line.tiles, kMostTiles));
  for (const ObjectTile& tile : std::span(line.fetched).first(tiles)) {
    const int left = tile.x >= 256 ? tile.x - 512 : tile.x;
    for (int dot = std::max(0, -left); dot < 8 && left + dot < 256; ++dot) {
      const int shift = tile.mirrored ? dot : 7 - dot;
      unsigned color = 0;
      for (int plane = 0; plane < 4; ++plane) {
        color |= (tile.data >> (shift + plane * 8) & 1U) << plane;
      }
      if (color != 0) {
        object_dots_[static_cast<std::size_t>(left + dot)] = {static_cast<std::uint8_t>(1 + (tile.priority & 3)),
                                                              static_cast<std::uint8_t>(tile.color + color), 0};
      }
    }
  }
}

// ---- the windows ----

void SnesPpu::run_windows(int x) {
  std::array<bool, 2> inside{};
  for (std::size_t window = 0; window < inside.size(); ++window) {
    window_begun_[window] = window_begun_[window] || x == window_left_[window];
    inside[window] = window_begun_[window] && !window_ended_[window];
    window_ended_[window] = window_ended_[window] || x == window_right_[window];
  }
  for (std::size_t layer = 0; uses_windows_ && layer <= kObjectLayer; ++layer) {
    const Window& window = windows_[layer];
    if ((window.hides[kMain] || window.hides[kSub]) && in_window(window, inside[0], inside[1])) {
      std::array<Pixel, 2>& out = layer == kObjectLayer ? object_out_ : layers_[layer].out;
      for (const Screen screen : {kMain, kSub}) {
        if (window.hides[screen]) {
          out[screen].priority = 0;
        }
      }
    }
  }
  color_on_ = colors_on(inside[0], inside[1]);
}

std::array<bool, 2> SnesPpu::colors_on(bool one, bool two) const {
  const bool in_colors = in_window(windows_[kColorWindow], one, two);
  const std::array<bool, 4> choices = {true, in_colors, !in_colors, false};
  return {choices[color_mask_[kMain] & 3], choices[color_mask_[kSub] & 3]};
}

bool SnesPpu::in_window(const Window& window, bool one, bool two) {
  one = one != window.inverted[0];
  two = two != window.inverted[1];
  if (!window.enabled[0]) {
    return two && window.enabled[1];
  }
  if (!window.enabled[1]) {
    return one;
  }
  switch (window.logic) {
  case 0:
    return one || two;
  case 1:
    return one && two;
  case 2:
    return one != two;
  default:
    return one == two;
  }
}

// ---- the two screens and their sum ----

void SnesPpu::add_screens(int x) {
  const int row = beam_.line() - 1;
  const bool half = pseudo_half_dots_ || half_dots();
  const std::uint16_t sub = half || add_sub_ ? sub_dot(half) : std::uint16_t{0};
  const std::uint16_t main = main_dot();
  if (row >= kRows) {
    return;
  }
  const std::size_t shown_row = static_cast<std::size_t>(row) * 2 + (shown_interlaced_ && beam_.field() ? 1 : 0);
  if (x == 0) {
    wide_[shown_row] = 0;
  }
  if (half) {
    wide_[shown_row] = 1;
  }
  const std::uint32_t brightness = std::uint32_t{brightness_} << kDotBits;
  std::uint32_t* const dots = dots_.data() + shown_row * kDots + static_cast<std::size_t>(x) * 2;
  dots[0] = brightness | (half ? sub : main);
  dots[1] = brightness | main;
}

std::uint16_t SnesPpu::color(std::uint8_t index) {
  color_shown_ = index;
  return colors_[index];
}

std::uint16_t SnesPpu::color_of(std::size_t layer, const Pixel& pixel) {
  if (layer != 0 || !direct_colors_ || (mode_ != 3 && mode_ != 4 && mode_ != 7)) {
    return color(pixel.color);
  }
  // The colour itself: three bits of red and green, two of blue, and one more each from the name
  const unsigned value = pixel.color;
  const unsigned group = pixel.group;
  return static_cast<std::uint16_t>((value << 7 & 0x6000) | (group << 10 & 0x1000) | (value << 4 & 0x0380) |
                                    (group << 5 & 0x0040) | (value << 2 & 0x001C) | (group << 1 & 0x0002));
}

// The layer that is in front on a screen, or kBackLayer.
std::size_t SnesPpu::front(Screen screen, Pixel& pixel) const {
  unsigned priority = 0;
  std::size_t layer = kBackLayer;
  for (std::size_t index = 0; index < used_layers_; ++index) {
    const Pixel& candidate = layers_[index].out[screen];
    if (candidate.priority > priority) {
      priority = candidate.priority;
      layer = index;
      pixel = candidate;
    }
  }
  const Pixel& candidate = object_out_[screen];
  if (candidate.priority != 0 && object_priorities_[candidate.priority - 1U] > priority) {
    layer = kObjectLayer;
    pixel = candidate;
  }
  return layer;
}

// The other screen's colour, and the half dot that it makes in the finer modes.
std::uint16_t SnesPpu::sub_dot(bool half) {
  if (shows_nothing()) {
    return 0;
  }
  Pixel pixel;
  const std::size_t layer = front(kSub, pixel);
  sub_empty_ = layer == kBackLayer;
  dot_color_[kSub] = sub_empty_ ? color(0) : color_of(layer, pixel);
  if (!half) {
    return 0;
  }
  const std::uint16_t own = dot_on_[kMain] ? dot_color_[kSub] : std::uint16_t{0};
  if (!dot_on_[kSub]) {
    return own;
  }
  return blend(own, dot_adds_sub_ ? dot_color_[kMain] : fixed_color());
}

std::uint16_t SnesPpu::main_dot() {
  if (shows_nothing()) {
    return 0;
  }
  Pixel pixel;
  const std::size_t layer = front(kMain, pixel);
  dot_color_[kMain] = layer == kBackLayer ? color(0) : color_of(layer, pixel);
  dot_on_[kSub] = added_[layer] && color_on_[kSub] && (layer != kObjectLayer || pixel.color >= kFirstAddedObject);
  dot_on_[kMain] = color_on_[kMain];
  const std::uint16_t own = dot_on_[kMain] ? dot_color_[kMain] : std::uint16_t{0};
  if (!dot_on_[kSub]) {
    return own;
  }
  const bool nothing_to_add = add_sub_ && sub_empty_; // then it is the fixed colour, in full
  dot_adds_sub_ = add_sub_ && !nothing_to_add;
  dot_halved_ = halved_ && dot_on_[kMain] && !nothing_to_add;
  return blend(own, dot_adds_sub_ ? dot_color_[kSub] : fixed_color());
}

// Red, green and blue at once, each kept within its five bits.
std::uint16_t SnesPpu::blend(std::uint16_t first, std::uint16_t second) const {
  constexpr unsigned kLowest = 0x0421;
  constexpr unsigned kCarries = 0x8420;
  constexpr unsigned kWithoutLowest = 0x7BDE;
  const unsigned x = first;
  const unsigned y = second;
  if (!subtracted_) {
    if (dot_halved_) {
      return static_cast<std::uint16_t>((x + y - ((x ^ y) & kLowest)) >> 1);
    }
    const unsigned sum = x + y;
    const unsigned carry = (sum - ((x ^ y) & kLowest)) & kCarries;
    return static_cast<std::uint16_t>((sum - carry) | (carry - (carry >> 5)));
  }
  const unsigned difference = x - y + kCarries;
  const unsigned borrow = (difference - ((x ^ y) & kCarries)) & kCarries;
  const unsigned rest = (difference - borrow) & (borrow - (borrow >> 5));
  return static_cast<std::uint16_t>(dot_halved_ ? (rest & kWithoutLowest) >> 1 : rest);
}

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A stretch of a line in one go. The registers stay as they are during a run, so the fetches and the dots don't have to
// take turns: each layer gives a row of dots, eight at a time, and the rows are put over each other. The stretch's last
// dot is left to run_dot(), which leaves the chip as if it had drawn them all. snes_ppu_tests.cpp compares the two
// ways.

#include "devices/video/snes_ppu/snes_ppu.h"

#include <algorithm>
#include <cstring>

namespace vitrine::devices {

namespace {

constexpr std::uint64_t kOnes = 0x0101010101010101;
constexpr std::uint64_t kHighs = kOnes << 7;
constexpr int kFewest = 8; // dots that are worth it

std::uint64_t eight(const std::uint8_t* from) {
  std::uint64_t value = 0;
  std::memcpy(&value, from, sizeof value);
  return value;
}
void put_eight(std::uint8_t* to, std::uint64_t value) { std::memcpy(to, &value, sizeof value); }

// FF for every byte whose highest bit is set
constexpr std::uint64_t whole(std::uint64_t highs) { return ((highs & kHighs) >> 7) * 0xFF; }
constexpr std::uint64_t filled(std::uint64_t bytes) { return whole(((bytes & ~kHighs) + ~kHighs) | bytes); }

// Each byte by itself
constexpr std::uint64_t sum(std::uint64_t one, std::uint64_t other) {
  return ((one & ~kHighs) + (other & ~kHighs)) ^ ((one ^ other) & kHighs);
}

} // namespace

// How many clocks from here can be done together.
int SnesPpu::clocks_together(int most) const {
  constexpr int kWorthIt = 4 * kFewest;
  const int clock = beam_.clock();
  const int clocks = std::min(most, kFirstFetch - clock) & ~1;
  if (clocks < kWorthIt || beam_.line() > kRows || half_dots() || pseudo_half_dots_ ||
      (direct_colors_ && (mode_ == 3 || mode_ == 4 || mode_ == 7))) {
    return 0;
  }
  // A mode of half dots earlier in the line leaves a layer where its names haven't been fetched.
  const int drawn = std::max(clock - kFirstDot + 1, 0) / 4;
  for (const Layer& layer : layers_) {
    if (layer.depth == Depth::Turned) {
      if (layer.mosaic) {
        return 0;
      }
    } else if (layer.depth != Depth::None) {
      if (const int ahead = layer.at * 8 + layer.dot - drawn; ahead < 0 || ahead > 7) {
        return 0;
      }
    }
  }
  return clocks;
}

void SnesPpu::run_together(int clocks) {
  const int begin = beam_.clock();
  const int end = begin + clocks;
  for (int clock = (begin + 7) & ~7; clock < end && clock <= kLastFind; clock += 8) {
    find_object(static_cast<unsigned>(clock >> 3));
  }
  if (beam_.line() == 0) {
    return;
  }
  for (int clock = (begin + 3) & ~3; clock < end && clock <= kLastLayerFetch; clock += 4) {
    fetch_layers(clock >> 2 & 7, clock);
  }
  if (begin <= kFirstDot && end > kFirstDot) {
    begin_dots();
  }
  // The dots come two clocks after the fetches.
  const auto dots_before = [](int clock) { return std::clamp((clock - kFirstDot + 1) / 4, 0, 256); };
  int x = begin > kFirstDot ? dots_before(begin) : 0;
  const int last = (end > kFirstDot ? dots_before(end) : 0) - 1;
  if (last - x >= kFewest) {
    draw_row(x, last - x);
    x = last;
  }
  for (; x <= last; ++x) {
    run_dot(false, x);
  }
}

// `count` dots from x on, and all that they change except what the dot after them sets anew.
void SnesPpu::draw_row(int x, int count) {
  Rows& rows = rows_;
  for (std::size_t index = 0; index < used_layers_; ++index) {
    Layer& layer = layers_[index];
    if (layer.depth == Depth::Turned) {
      make_turned_row(index, count, rows.layers[index]);
    } else if (layer.depth != Depth::None) {
      make_row(layer, x, count, mosaic_size_, rows.layers[index]);
    }
  }

  // Where each window's part is.
  std::array<int, 2> from{};
  std::array<int, 2> to{};
  for (std::size_t window = 0; window < 2; ++window) {
    const auto place = [&](int edge) { return edge >= x && edge < x + count ? edge - x : count; };
    const int left = place(window_left_[window]);
    const int right = place(window_right_[window]);
    from[window] = window_begun_[window] ? 0 : left;
    to[window] = window_ended_[window] ? 0 : std::min(right + 1, count);
    window_begun_[window] = window_begun_[window] || left < count;
    window_ended_[window] = window_ended_[window] || right < count;
    if (from[window] >= to[window]) {
      from[window] = to[window] = count;
    }
  }

  const int row = beam_.line() - 1;
  const std::size_t shown_row = static_cast<std::size_t>(row) * 2 + (shown_interlaced_ && beam_.field() ? 1 : 0);
  if (x == 0) {
    wide_[shown_row] = 0;
  }
  std::uint32_t* const dots = dots_.data() + shown_row * kDots + static_cast<std::size_t>(x) * 2;
  if (shows_nothing()) {
    std::fill_n(dots, count * 2, std::uint32_t{brightness_} << kDotBits);
    return;
  }

  if (objects_there_ && (object_on_[kMain] || object_on_[kSub])) {
    for (int dot = 0; dot < count; ++dot) {
      const Pixel& pixel = object_dots_[static_cast<std::size_t>(x + dot)];
      const auto at = static_cast<std::size_t>(dot);
      rows.objects.priority[at] = pixel.priority != 0 ? object_priorities_[pixel.priority - 1U] : std::uint8_t{0};
      rows.objects.color[at] = pixel.color;
    }
  }
  // Between the windows' edges all dots are treated alike.
  std::array<int, 6> edges{0, from[0], to[0], from[1], to[1], count};
  std::ranges::sort(edges);
  for (std::size_t part = 0; part + 1 < edges.size(); ++part) {
    const int begin = edges[part];
    if (begin < edges[part + 1]) {
      add_rows(begin, edges[part + 1], begin >= from[0] && begin < to[0], begin >= from[1] && begin < to[1], dots);
    }
  }
}

void SnesPpu::make_row(Layer& layer, int x, int count, int size, Row& row) {
  constexpr std::array<std::uint64_t, 3> kMasks = {kOnes * 0x03, kOnes * 0x0F, kOnes * 0xFF};
  const std::uint64_t mask = kMasks[static_cast<std::size_t>(layer.depth)];
  const int first = layer.at * 8 + layer.dot;
  for (int done = 0; done < count;) {
    Tile& tile = layer.tiles[layer.at];
    const int part = std::min(8 - layer.dot, count - done);
    const std::uint64_t colors = tile.dots & mask;
    const std::uint64_t there = filled(colors);
    put_eight(row.color.data() + done, sum(colors, kOnes * tile.color) & there);
    put_eight(row.priority.data() + done, kOnes * tile.priority & there);
    tile.dots = part == 8 ? 0 : tile.dots >> part * 8;
    done += part;
    layer.dot = (layer.dot + part) & 7;
    layer.at = static_cast<std::uint8_t>(layer.at + (layer.dot == 0 ? 1 : 0));
  }

  // The mosaic's squares go on without being shown.
  int next = x == 0 ? 0 : static_cast<std::uint16_t>(layer.mosaic_left - 1);
  if (next >= count) {
    layer.mosaic_left = static_cast<std::uint16_t>(layer.mosaic_left - count);
  }
  const auto repeat = [&](int from, int to, std::uint8_t priority, std::uint8_t color) {
    std::fill(row.priority.begin() + from, row.priority.begin() + to, priority);
    std::fill(row.color.begin() + from, row.color.begin() + to, color);
  };
  if (layer.mosaic) {
    const Pixel& pixel = layer.mosaic_pixel;
    repeat(0, std::min(next, count), pixel.color != 0 ? pixel.priority : std::uint8_t{0}, pixel.color);
  } else if (next < count) {
    next += (count - 1 - next) / size * size;
  }
  for (; next < count; next += size) {
    const auto at = static_cast<std::size_t>(next);
    if (layer.mosaic) {
      repeat(next, std::min(next + size, count), row.priority[at], row.color[at]);
    }
    if (next + size >= count) {
      const Tile& tile = layer.tiles[static_cast<std::size_t>(first + next) / 8];
      layer.mosaic_pixel = {tile.priority, row.color[at], tile.group};
      layer.mosaic_left = static_cast<std::uint16_t>(size - (count - 1 - next));
    }
  }
}

void SnesPpu::make_turned_row(std::size_t index, int count, Row& row) {
  Layer& layer = layers_[index];
  const TurnedLine line = turned_line();
  int x = layer.mosaic_dot;
  layer.mosaic_dot = static_cast<std::uint16_t>(layer.mosaic_dot + count);
  if (!layer.shown[kMain] && !layer.shown[kSub]) {
    return;
  }
  for (int dot = 0; dot < count; ++dot, ++x) {
    const Pixel pixel = turned_pixel(index, line, x);
    row.priority[static_cast<std::size_t>(dot)] = pixel.priority;
    row.color[static_cast<std::size_t>(dot)] = pixel.color;
  }
}

// What is in front on a screen: its colour, and which layer it is of.
void SnesPpu::find_fronts(Screen screen, int begin, int end, bool one, bool two, Front& front) const {
  struct Shown {
    const Row* row;
    std::uint64_t index;
  };
  std::array<Shown, kLayers + 1> shown{};
  std::size_t count = 0;
  const auto add = [&](std::size_t index, bool on, const Row& row) {
    const Window& window = windows_[index];
    if (on && !(window.hides[screen] && in_window(window, one, two))) {
      shown[count++] = {&row, kOnes * index};
    }
  };
  for (std::size_t index = 0; index < used_layers_; ++index) {
    add(index, layers_[index].depth != Depth::None && layers_[index].shown[screen], rows_.layers[index]);
  }
  add(kObjectLayer, objects_there_ && object_on_[screen], rows_.objects);

  for (int at = begin; at < end; at += 8) {
    std::uint64_t highest = 0;
    std::uint64_t color = 0;
    std::uint64_t layer = kOnes * kBackLayer;
    for (std::size_t number = 0; number < count; ++number) {
      const Row& row = *shown[number].row;
      const std::uint64_t priority = eight(row.priority.data() + at);
      const std::uint64_t above = whole(~((highest | kHighs) - priority)); // priorities have seven bits
      highest = (highest & ~above) | (priority & above);
      color = (color & ~above) | (eight(row.color.data() + at) & above);
      layer = (layer & ~above) | (shown[number].index & above);
    }
    put_eight(front.color.data() + at, color);
    put_eight(front.layer.data() + at, layer);
  }
}

void SnesPpu::add_rows(int begin, int end, bool one, bool two, std::uint32_t* dots) {
  const std::uint32_t brightness = std::uint32_t{brightness_} << kDotBits;
  const std::array<bool, 2> on = colors_on(one, two);
  Front& main = rows_.main;
  Front& sub = rows_.sub;
  find_fronts(kMain, begin, end, one, two, main);

  const auto put = [&](int at, std::uint32_t color) { dots[at * 2] = dots[at * 2 + 1] = brightness | color; };
  const std::uint16_t kept = on[kMain] ? 0xFFFF : 0;
  if (!on[kSub] || std::ranges::none_of(added_, [](bool added) { return added; })) {
    for (int at = begin; at < end; ++at) {
      put(at, colors_[main.color[static_cast<std::size_t>(at)]] & kept);
    }
    return;
  }
  if (add_sub_) {
    find_fronts(kSub, begin, end, one, two, sub);
  }
  const std::uint16_t fixed = fixed_color();
  for (int at = begin; at < end; ++at) {
    const auto place = static_cast<std::size_t>(at);
    const std::uint8_t color = main.color[place];
    const std::uint8_t layer = main.layer[place];
    const auto own = static_cast<std::uint16_t>(colors_[color] & kept);
    if (!added_[layer] || (layer == kObjectLayer && color < kFirstAddedObject)) {
      put(at, own);
      continue;
    }
    const bool nothing_to_add = add_sub_ && sub.layer[place] == kBackLayer;
    dot_adds_sub_ = add_sub_ && !nothing_to_add;
    dot_halved_ = halved_ && on[kMain] && !nothing_to_add;
    put(at, blend(own, dot_adds_sub_ ? colors_[sub.color[place]] : fixed));
  }
}

} // namespace vitrine::devices

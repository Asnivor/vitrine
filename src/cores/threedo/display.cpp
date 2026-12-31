// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/3do_madam.cpp, 3do_amy.cpp (the lines on which the list runs, how many
// words one entry can have), license BSD-3-Clause, copyright-holders Angelo Salese

#include "cores/threedo/display.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::threedo {

namespace {

constexpr std::uint32_t kOpaque = 0xFF000000;
constexpr std::uint32_t kVideoRam = 0x200000; // the list must be in it

constexpr std::array<int, 8> kWidths{320, 384, 512, 640, 1024, 0, 0, 0};

// 1/distance^2.5, by the square of the distance in half pixels. The patent gives a table of the mixes and says that
// they are weighted by distance; this power comes nearest to it (docs/threedo.md).
constexpr std::array<std::int64_t, 19> kNearness = [] {
  std::array<std::int64_t, 19> table{};
  table[1] = 1'000'000;
  table[2] = 420'448;
  table[4] = 176'777;
  table[5] = 133'748;
  table[8] = 74'325;
  table[9] = 64'150;
  table[10] = 56'234;
  table[13] = 40'511;
  table[18] = 26'972;
  return table;
}();

// The weights by whether the dot is smoothed down (2) and across (1), then by the positions.
using Mixes = std::array<std::array<Display::Weights, 256>, 4>;

const Mixes& mixes() {
  static const Mixes kMixes = [] {
    Mixes table{};
    for (unsigned smooth = 0; smooth < table.size(); ++smooth) {
      for (unsigned positions = 0; positions < table[smooth].size(); ++positions) {
        Display::Weights weights = Display::weigh(positions);
        const auto give = [&weights](std::size_t from, std::size_t to) {
          weights[to] = static_cast<std::uint8_t>(weights[to] + weights[from]);
          weights[from] = 0;
        };
        if ((smooth & 2) == 0) { // what is above or below goes to its own line's
          give(2, 0);
          give(3, 1);
        }
        if ((smooth & 1) == 0) {
          give(1, 0);
          give(3, 2);
        }
        table[smooth][positions] = weights;
      }
    }
    return table;
  }();
  return kMixes;
}

} // namespace

// Seen from a dot in the lower left quarter of its pixel: the pixels are its own, the one to the left, the one below
// and the one between those. Other dots are its mirror images.
Display::Weights Display::weigh(unsigned positions) {
  constexpr std::array<std::array<int, 2>, 4> kPixelsAt{{{0, 0}, {0, -2}, {2, 0}, {2, -2}}}; // rows and columns, halves
  std::array<std::int64_t, 4> nearness{};
  std::int64_t all = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    const int down = kPixelsAt[i][0] + static_cast<int>(positions >> (7 - 2 * i) & 1) - 1;
    const int across = kPixelsAt[i][1] + static_cast<int>(positions >> (6 - 2 * i) & 1);
    const int distance = down * down + across * across;
    if (distance == 0)
      return {4, 0, 0, 0}; // the dot's own colour
    nearness[i] = kNearness[static_cast<std::size_t>(distance)];
    all += nearness[i];
  }
  Weights weights{};
  std::array<std::int64_t, 4> rest{};
  int given = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    weights[i] = static_cast<std::uint8_t>(4 * nearness[i] / all);
    rest[i] = 4 * nearness[i] % all;
    given += weights[i];
  }
  for (; given < 4; ++given) {
    constexpr std::array<std::size_t, 4> kFirst{0, 2, 1, 3}; // of equals
    std::size_t most = kFirst[0];
    for (const std::size_t i : kFirst) {
      if (rest[i] > rest[most])
        most = i;
    }
    ++weights[most];
    rest[most] = -1;
  }
  return weights;
}

Display::Display() : picture_(static_cast<std::size_t>(kWidth * kHeight), kOpaque) { reset(); }

void Display::reset() {
  running_ = false;
  shown_ = false;
  has_picture_ = false;
  plain_ = {};
  window_ = {};
  has_windows_ = has_background_ = swaps_ = repeats_ = colours_only_ = skip_down_ = false;
  for (std::uint32_t i = 0; i < 32; ++i)
    palette_[i] = (i << 3 | i >> 2) * 0x010101;
  palette_[kBackground] = 0;
  previous_palette_ = palette_;
}

void Display::begin_field(std::uint32_t list, bool on) {
  list_ = list;
  running_ = on;
  line_ = 0;
  lines_left_ = 0;
  above_drawn_ = false;
  colours_only_ = false;
}

std::uint32_t Display::next_line(std::uint32_t address) const {
  return (address & 2) != 0 ? (address & ~2U) + static_cast<std::uint32_t>(width_) * 4 : address | 2;
}

void Display::draw_line(const Memory& memory) {
  if (line_ >= kHidden + kLines)
    return;
  // An entry of no lines has its effect, and the next follows at once.
  constexpr int kMostEntries = 16;
  for (int entries = 0; running_ && lines_left_ == 0; ++entries) {
    if (entries == kMostEntries || (list_ & kVideoRam) == 0) {
      running_ = false;
      break;
    }
    read_entry(memory);
  }

  const int line = line_ - kHidden;
  const bool has_line = running_ && has_picture_;
  if (has_line && shown_ && line >= 0) {
    read_line(memory, current_, palette_, here_);
    // The lower half of the line before is between two lines, as is the upper half of this one.
    if (above_drawn_)
      draw_row(2 * line - 1, above_, here_, true);
    read_line(memory, previous_, previous_palette_, above_);
    draw_row(2 * line, here_, above_, false);
    above_ = here_;
    above_drawn_ = true;
  } else if (line >= 0) {
    if (above_drawn_)
      draw_row(2 * line - 1, above_, above_, true);
    darken_row(2 * line);
    darken_row(2 * line + 1);
    above_drawn_ = false;
  }
  if (has_line) {
    previous_ = follows_ ? current_ : next_line(previous_);
    current_ = next_line(current_);
  }
  previous_palette_ = palette_;
  skip_down_ = false;
  ++line_;
  if (running_ && --lines_left_ == 0)
    list_ = next_entry_;
}

void Display::end_field() {
  if (above_drawn_)
    draw_row(2 * (line_ - kHidden) - 1, above_, above_, true);
  above_drawn_ = false;
}

void Display::darken_row(int row) {
  std::ranges::fill(std::span(picture_).subspan(static_cast<std::size_t>(row * kWidth), kWidth), kOpaque);
}

void Display::read_entry(const Memory& memory) {
  constexpr std::uint32_t kMostWords = 34; // the blanking has no time for more
  const std::uint32_t first = memory.read(list_);
  lines_left_ = static_cast<std::int32_t>(first & 0x1FF);
  const std::uint32_t words = std::min(first >> 9 & 0x3F, kMostWords);
  const bool keeps = (first >> 16 & 1) == 0;
  if (!keeps)
    current_ = memory.read(list_ + 4) & ~1U;
  if ((first >> 15 & 1) != 0) {
    previous_ = memory.read(list_ + 8) & ~1U;
  }
  follows_ = (first >> 17 & 1) != 0;
  has_picture_ = (first >> 21 & 1) != 0;
  width_ = kWidths[first >> 23 & 7];
  has_picture_ = has_picture_ && width_ != 0;
  const std::uint32_t next = memory.read(list_ + 12);
  next_entry_ = ((first >> 18 & 1) != 0 ? list_ + 16 + next : next) & ~3U;
  for (std::uint32_t i = 0; i < words; ++i)
    obey(memory.read(list_ + 16 + i * 4));
  if (lines_left_ == 0)
    list_ = next_entry_;
}

void Display::choose(Mode& mode, std::uint32_t vertical, std::uint32_t horizontal, std::uint32_t blue) {
  constexpr std::uint32_t kAsBefore = 3;
  if ((vertical & 3) != kAsBefore)
    mode.vertical = static_cast<std::uint8_t>(vertical & 3);
  if ((horizontal & 3) != kAsBefore)
    mode.horizontal = static_cast<std::uint8_t>(horizontal & 3);
  if ((blue & 3) != kAsBefore)
    mode.blue = static_cast<std::uint8_t>(blue & 3);
}

void Display::obey(std::uint32_t word) {
  if ((word & 1U << 31) == 0) {
    std::uint32_t mask = 0xFFFFFF;
    switch (word >> 29 & 3) {
    case 1:
      mask = 0x0000FF;
      break;
    case 2:
      mask = 0x00FF00;
      break;
    case 3:
      mask = 0xFF0000;
      break;
    default:
      break;
    }
    std::uint32_t& entry = palette_[word >> 24 & 31];
    entry = (entry & ~mask) | (word & mask);
    return;
  }
  if (word >> 29 == 7) {
    if (word >> 24 == 0xE0)
      palette_[kBackground] = word & 0xFFFFFF;
    return;
  }
  if (word >> 29 != 6 || colours_only_)
    return;
  has_windows_ = (word & 1U << 25) != 0;
  has_background_ = (word & 1U << 22) != 0;
  swaps_ = (word & 1U << 21) != 0;
  choose(window_, word >> 19, word >> 17, word >> 15);
  window_.smooth_down = (word & 1U << 14) != 0;
  window_.smooth_across = (word & 1U << 13) != 0;
  repeats_ = (word & 1U << 11) != 0;
  choose(plain_, word >> 8, word >> 6, word >> 4);
  plain_.smooth_down = (word & 1U << 3) != 0;
  plain_.smooth_across = (word & 1U << 2) != 0;
  colours_only_ = (word & 2) != 0;
  skip_down_ = (word & 1) != 0;
}

void Display::read_line(const Memory& memory, std::uint32_t address, const std::array<std::uint32_t, 33>& palette,
                        Line& line) {
  // What the two modes make of a pixel: the bits that choose its place, or the choice itself.
  struct Way {
    std::uint32_t vertical, horizontal; // the bits that are looked at
    std::uint8_t position;              // what is set whatever they are
    std::uint8_t smooth;
  };
  const std::uint8_t down = swaps_ ? 1 : 2, across = swaps_ ? 2 : 1;
  const auto way = [&](const Mode& mode) {
    return Way{
        mode.vertical == 2 ? 0x8000U : 0U, mode.horizontal == 2 ? 1U : 0U,
        static_cast<std::uint8_t>((mode.vertical == 1 ? down : 0) | (mode.horizontal == 1 ? across : 0)),
        static_cast<std::uint8_t>((mode.smooth_down && !skip_down_ ? kDown : 0) | (mode.smooth_across ? kAcross : 0))};
  };
  const std::array<Way, 2> ways{way(plain_), way(window_)};
  const std::uint32_t windows = has_windows_ ? 0x8000 : 0;
  for (Dot& dot : line) {
    const std::uint32_t pixel = memory.read_half(address);
    address += 4;
    const bool window = (pixel & windows) != 0;
    const Mode& mode = window ? window_ : plain_;
    const Way& its = ways[window ? 1 : 0];
    dot.position = static_cast<std::uint8_t>(its.position | ((pixel & its.vertical) != 0 ? down : 0) |
                                             ((pixel & its.horizontal) != 0 ? across : 0));
    dot.smooth = its.smooth;
    if ((pixel & 0x7FFF) == 0 && has_background_) {
      dot.colour = palette[kBackground] & 0xFFFFFF;
      continue;
    }
    std::uint32_t blue = pixel & 30;
    if (mode.blue != 0)
      blue |= mode.blue == 1 ? pixel & 1 : pixel >> 5 & 1;
    const std::uint32_t red = pixel >> 10 & 31, green = pixel >> 5 & 31;
    if (window) {
      const std::uint32_t pens = red << 16 | green << 8 | blue;
      dot.colour = pens << 3 | (repeats_ ? pens >> 2 & 0x070707 : 0);
    } else {
      dot.colour = (palette[red] & 0xFF0000) | (palette[green] & 0x00FF00) | (palette[blue] & 0x0000FF);
    }
  }
}

void Display::draw_row(int row, const Line& own, const Line& other, bool lower) {
  constexpr std::uint32_t kRedBlue = 0xFF00FF, kGreen = 0x00FF00;
  const Mixes& tables = mixes();
  std::uint32_t* out = picture_.data() + static_cast<std::ptrdiff_t>(row) * kWidth;
  // Turned so that every dot is in the lower left quarter.
  const unsigned turn_down = lower ? 0 : 2;
  for (int x = 0; x < kPixels; ++x) {
    const auto here = static_cast<std::size_t>(x);
    const Dot& dot = own[here];
    if (dot.smooth == 0) {
      *out++ = kOpaque | dot.colour;
      *out++ = kOpaque | dot.colour;
      continue;
    }
    const std::array<Weights, 256>& table = tables[dot.smooth];
    const Dot& across = other[here];
    for (unsigned right = 0; right < 2; ++right) {
      const auto beside = static_cast<std::size_t>(std::clamp(x + (right != 0 ? 1 : -1), 0, kPixels - 1));
      const Dot& second = own[beside];
      const Dot& fourth = other[beside];
      if (dot.colour == second.colour && dot.colour == across.colour && dot.colour == fourth.colour) {
        *out++ = kOpaque | dot.colour; // whatever the weights
        continue;
      }
      constexpr unsigned kEach = 0x55; // a turn for all four
      const unsigned positions =
          (dot.position << 6U | second.position << 4U | across.position << 2U | fourth.position) ^
          (turn_down | right) * kEach;
      const Weights& weights = table[positions];
      const auto mixed = [&](std::uint32_t part) {
        return (weights[0] * (dot.colour & part) + weights[1] * (second.colour & part) +
                weights[2] * (across.colour & part) + weights[3] * (fourth.colour & part)) >>
                   2 &
               part;
      };
      *out++ = kOpaque | mixed(kRedBlue) | mixed(kGreen);
    }
  }
}

void Display::sync_state(emu::StateArchive& archive) {
  archive.section("display", 1, [&] {
    archive.sync("list", list_);
    archive.sync("running", running_);
    archive.sync("shown", shown_);
    archive.sync("line", line_);
    archive.sync("lines_left", lines_left_);
    archive.sync("next_entry", next_entry_);
    archive.sync("current", current_);
    archive.sync("previous", previous_);
    archive.sync("width", width_);
    archive.sync("has_picture", has_picture_);
    archive.sync("follows", follows_);
    archive.sync_array("palette", std::span(palette_));
    archive.sync_array("previous_palette", std::span(previous_palette_));
    for (Mode* mode : {&plain_, &window_}) {
      archive.sync("vertical", mode->vertical);
      archive.sync("horizontal", mode->horizontal);
      archive.sync("blue", mode->blue);
      archive.sync("smooth_down", mode->smooth_down);
      archive.sync("smooth_across", mode->smooth_across);
    }
    archive.sync("has_windows", has_windows_);
    archive.sync("has_background", has_background_);
    archive.sync("swaps", swaps_);
    archive.sync("repeats", repeats_);
    archive.sync("colours_only", colours_only_);
    archive.sync("skip_down", skip_down_);
    // A state is taken between two fields, so there is no line in work. The picture itself comes with the next field.
    if (archive.is_reading())
      above_drawn_ = false;
  });
}

} // namespace vitrine::cores::threedo

// SPDX-License-Identifier: MIT
// Copyright (c) 2020 Themaister
// Derived from: parallel-rdp @ 1cecd042b2619bc505c12bfdc713808386f2b54d parallel-rdp/shaders/vi_{fetch,divot,scale}.frag
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/n64/video.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace vitrine::cores::n64 {
namespace {

constexpr int kWhole = 7; // the coverage of a dot that no edge crosses

// The frame buffer as the VI reads it.
struct Source {
  std::span<const std::uint8_t> ram, hidden;
  const devices::n64_rdp::Drawing* drawing;
  unsigned origin, width, control;

  // `count` dots of a row, from `x`. Past the end of memory they are black.
  void read(int x, int y, int count, Video::Dot* out) const {
    const unsigned index = static_cast<unsigned>(x) + static_cast<unsigned>(y) * width;
    const bool wide = (control & 3) == 3;
    const bool aa = (control & 512) == 0;
    const unsigned bytes = wide ? 4 : 2;
    if (drawing != nullptr) {
      constexpr int kStep = 1024; // dots, no more than a page
      for (int n = 0; n < count; n += kStep) {
        drawing->before_read((origin + (index + static_cast<unsigned>(n)) * bytes) & 0xffffff);
      }
      drawing->before_read((origin + (index + static_cast<unsigned>(std::max(count, 1) - 1)) * bytes) & 0xffffff);
    }
    for (int n = 0; n < count; ++n) {
      const unsigned address = (origin + (index + static_cast<unsigned>(n)) * bytes) & 0xffffff;
      if (address + bytes > ram.size()) {
        out[n] = {};
        continue;
      }
      const auto* p = ram.data() + address;
      if (wide) {
        out[n] = {{p[0], p[1], p[2]}, static_cast<std::uint8_t>(aa ? p[3] >> 5 : kWhole)};
        continue;
      }
      const int bits = (hidden[address >> 3] >> (address & 6)) & 3;
      out[n] = {{static_cast<std::uint8_t>(p[0] & 248), static_cast<std::uint8_t>(((p[0] << 5) | (p[1] >> 3)) & 248),
                 static_cast<std::uint8_t>((p[1] << 2) & 248)},
                static_cast<std::uint8_t>(aa ? ((p[1] & 1) << 2) | bits : kWhole)};
    }
  }
};

// A dot on an edge takes its missing part from the second nearest to it in brightness of six neighbours.
Video::Dot smooth(const Video::Dot* above, const Video::Dot* here, const Video::Dot* below) {
  auto dot = *here;
  const std::array<const Video::Dot*, 6> around{above - 1, above + 1, here - 2, here + 2, below - 1, below + 1};
  for (unsigned i = 0; i < 3; ++i) {
    int lo = dot.rgb[i], hi = lo, second_lo = lo, second_hi = lo;
    for (const auto* other : around) {
      if (other->coverage == kWhole) {
        const int v = other->rgb[i];
        second_lo = std::min(second_lo, std::max(lo, v));
        second_hi = std::max(second_hi, std::min(hi, v));
        lo = std::min(lo, v);
        hi = std::max(hi, v);
      }
    }
    const int difference = second_lo + second_hi - 2 * dot.rgb[i];
    dot.rgb[i] = static_cast<std::uint8_t>(dot.rgb[i] + ((difference * (kWhole - dot.coverage) + 4) >> 3));
  }
  return dot;
}

// Undoes the ordered dither of a frame buffer with five bits to a colour: a colour moves by one for every dot of the
// nine round it that is brighter or darker. Two dots at once, each byte by itself. The coverage's byte stays as it is.
void restore(const Video::Dot* above, const Video::Dot* here, const Video::Dot* below, Video::Dot* out) {
  static_assert(sizeof(Video::Dot) == 4);
  constexpr std::uint64_t kOnes = 0x0101010101010101;
  const auto pair = [](const Video::Dot* dots) {
    std::uint64_t value = 0;
    std::memcpy(&value, dots, 8);
    return value;
  };
  const auto fives = [&](const Video::Dot* dots) { return pair(dots) >> 3 & 31 * kOnes; };
  const std::uint64_t middle = fives(here);
  std::uint64_t sum = pair(here);
  for (const auto* row : {above, here, below}) {
    for (int dx = -1; dx <= 1; ++dx) {
      const std::uint64_t difference = (fives(row + dx) | 64 * kOnes) - middle; // 64 where they are alike
      sum += ((difference + 63 * kOnes) >> 7 & kOnes) + ((difference + 64 * kOnes) >> 7 & kOnes) - kOnes;
    }
  }
  std::memcpy(out, &sum, 8);
}

int lerp(int a, int b, int fraction) {
  return a + (((b - a) * fraction + 16) >> 5);
}

const auto kGamma = [] {
  std::array<std::uint8_t, 16384> table{};
  unsigned root = 0;
  for (unsigned n = 0; n < table.size(); ++n) {
    if ((root + 1) * (root + 1) <= n) {
      ++root;
    }
    table[n] = static_cast<std::uint8_t>(root * 2);
  }
  return table;
}();

} // namespace

// Row `row` of those read, its edges smoothed, into filtered_[row].
void Video::filter(unsigned control, unsigned row, int count) {
  const auto* const above = read_[row].data() + kMargin;
  const auto* const here = read_[row + 1].data() + kMargin;
  const auto* const below = read_[row + 2].data() + kMargin;
  const bool dithered = (control & 0x10000) != 0;
  auto* const edges = smoothed_.data() + 1;
  for (int x = -1; dithered && x <= count; x += 2) {
    restore(above + x, here + x, below + x, edges + x);
  }
  for (int x = -1; x <= count; ++x) {
    if (here[x].coverage < kWhole) {
      edges[x] = smooth(above + x, here + x, below + x);
    } else if (!dithered) {
      edges[x] = here[x];
    }
  }
  auto* const out = filtered_[row].data();
  std::copy_n(edges, count, out);
  if ((control & 16) != 0) { // the divot filter: no dot may stand out from both its neighbours at an edge
    for (int x = 0; x < count; ++x) {
      const auto& left = edges[x - 1];
      const auto& right = edges[x + 1];
      if ((left.coverage & edges[x].coverage & right.coverage) != kWhole) {
        for (unsigned n = 0; n < 3; ++n) {
          out[x].rgb[n] =
              std::clamp(edges[x].rgb[n], std::min(left.rgb[n], right.rgb[n]), std::max(left.rgb[n], right.rgb[n]));
        }
      }
    }
  }
}

void Video::power(bool pal) {
  height_ = pal ? 288 : 240;
  noise_ = 1;
  picture_.fill(0xff000000);
  scanning_.fill(0xff000000);
}

void Video::line(const std::array<std::uint32_t, 16>& vi, std::span<const std::uint8_t> memory,
                 std::span<const std::uint8_t> hidden, const devices::n64_rdp::Drawing* drawing) {
  const auto control = vi[0];
  const bool pal = (vi[6] & 1023) > 550;
  const int rows = pal ? 288 : 240;
  const int hbase = pal ? 128 : 108;
  const int vbase = pal ? 44 : 34;
  const int half_line = vi[4] & 1023;
  const int row = (half_line - vbase) >> 1;
  if (row < 0 || row >= rows) {
    return;
  }
  const bool interlace = (control & 64) != 0;
  const int output = interlace ? row * 2 + (half_line & 1) : row;
  auto* target = scanning_.data() + output * kWidth;
  std::fill_n(target, kWidth, 0xff000000);
  const int left = static_cast<int>((vi[9] >> 16) & 1023) - hbase;
  const int right = static_cast<int>(vi[9] & 1023) - hbase;
  const int top = (static_cast<int>((vi[10] >> 16) & 1023) - vbase) / 2;
  const int count = (static_cast<int>(vi[10] & 1023) - static_cast<int>((vi[10] >> 16) & 1023)) >> 1;
  const Source source{memory, hidden, drawing, vi[1] & 0xffffff, vi[2] & 4095, control};
  if (row >= top && row < top + count && left < right && (control & 3) >= 2 && source.width) {
    const bool scale = (control & 0x300) != 0x300;
    const int sy = static_cast<int>((vi[13] >> 16) & 4095) + (row - top) * static_cast<int>(vi[13] & 4095);
    const int fy = scale ? (sy >> 5) & 31 : 0;
    const int y = sy >> 10;
    const int sx0 = static_cast<int>((vi[12] >> 16) & 4095);
    const int step = static_cast<int>(vi[12] & 4095);
    const int from = std::max(0, left), to = std::min(kWidth, right);
    // The dots that are needed: from `start`, and one more for the last one's right neighbour.
    const int start = (sx0 + (from - left) * step) >> 10;
    const int dots = from < to ? ((sx0 + (to - 1 - left) * step) >> 10) - start + 2 : 0;
    const unsigned rows_needed = fy != 0 ? 4 : 3;
    for (unsigned n = 0; n < rows_needed; ++n) {
      source.read(start - kMargin, y - 1 + static_cast<int>(n), dots + 2 * kMargin, read_[n].data());
    }
    filter(control, 0, dots);
    if (fy != 0) {
      filter(control, 1, dots);
      for (int x = 0; x < dots; ++x) {
        for (unsigned n = 0; n < 3; ++n) {
          auto& value = filtered_[0][static_cast<std::size_t>(x)].rgb[n];
          value = static_cast<std::uint8_t>(lerp(value, filtered_[1][static_cast<std::size_t>(x)].rgb[n], fy));
        }
      }
    }
    for (int x = from; x < to; ++x) {
      const int sx = sx0 + (x - left) * step;
      const auto* const dot = &filtered_[0][static_cast<std::size_t>((sx >> 10) - start)];
      const auto& a = dot[0].rgb;
      const auto& b = dot[1].rgb;
      const int fx = scale ? (sx >> 5) & 31 : 0;
      if (control & 4) {
        noise_ ^= noise_ << 13;
        noise_ ^= noise_ >> 17;
        noise_ ^= noise_ << 5;
      }
      unsigned packed = 255;
      for (unsigned n = 0; n < 3; ++n) {
        const unsigned noise = (control & 4) ? (noise_ >> (n * 6)) & 63 : 0;
        unsigned value = static_cast<unsigned>(std::clamp(lerp(a[n], b[n], fx), 0, 255));
        value = (control & 8) ? kGamma[value * 64 + noise] : std::min(255u, value + (noise & 1));
        packed = (packed << 8) | value;
      }
      target[x] = packed;
    }
  }
  if (row + 1 == rows) {
    height_ = interlace ? rows * 2 : rows;
    std::copy_n(scanning_.data(), kWidth * height_, picture_.data());
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.sync("noise", noise_);
  archive.sync("height", height_);
  archive.sync_array("scanning", std::span(scanning_));
  archive.sync_array("picture", std::span(picture_));
  if (archive.is_reading()) {
    height_ = std::clamp(height_, 1, 2 * kRows);
  }
}

} // namespace vitrine::cores::n64

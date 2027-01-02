// SPDX-License-Identifier: MIT
// Copyright (c) 2020 Themaister
// Derived from: parallel-rdp @ 1cecd042b2619bc505c12bfdc713808386f2b54d parallel-rdp/shaders/vi_{fetch,divot,scale}.frag
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/n64/video.h"

#include <algorithm>

namespace vitrine::cores::n64 {
namespace {

struct Pixel {
  std::array<int, 3> rgb;
  int coverage;
};

struct Source {
  std::span<const std::uint8_t> ram, hidden;
  unsigned origin, width, control;

  Pixel fetch(int x, int y) const {
    const unsigned index = static_cast<unsigned>(x) + static_cast<unsigned>(y) * width;
    const bool wide = (control & 3) == 3;
    const unsigned address = (origin + index * (wide ? 4 : 2)) & 0xffffff;
    if (address + (wide ? 3 : 1) >= ram.size()) {
      return {};
    }
    const auto* p = ram.data() + address;
    const bool aa = (control & 512) == 0;
    if (wide) {
      return {{p[0], p[1], p[2]}, aa ? p[3] >> 5 : 7};
    }
    const int bits = (hidden[address >> 3] >> (address & 6)) & 3;
    const int coverage = aa ? ((p[1] & 1) << 2) | bits : 7;
    return {{p[0] & 248, ((p[0] << 5) | (p[1] >> 3)) & 248, (p[1] << 2) & 248}, coverage};
  }

  Pixel filter(int x, int y) const {
    auto mid = fetch(x, y);
    if (mid.coverage < 7) {
      auto lo = mid.rgb, hi = mid.rgb, second_lo = lo, second_hi = hi;
      const auto consider = [&](int dx, int dy) {
        const auto pixel = fetch(x + dx, y + dy);
        if (pixel.coverage == 7) {
          for (unsigned i = 0; i < 3; ++i) {
            const int v = pixel.rgb[i];
            second_lo[i] = std::min(second_lo[i], std::max(lo[i], v));
            second_hi[i] = std::max(second_hi[i], std::min(hi[i], v));
            lo[i] = std::min(lo[i], v);
            hi[i] = std::max(hi[i], v);
          }
        }
      };
      consider(-1, -1);
      consider(1, -1);
      consider(-2, 0);
      consider(2, 0);
      consider(-1, 1);
      consider(1, 1);
      for (unsigned i = 0; i < 3; ++i) {
        const int diff = second_lo[i] + second_hi[i] - 2 * mid.rgb[i];
        mid.rgb[i] += (diff * (7 - mid.coverage) + 4) >> 3;
      }
    } else if (control & 0x10000) {
      auto sum = mid.rgb;
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
          if (dx || dy) {
            const auto other = fetch(x + dx, y + dy);
            for (unsigned i = 0; i < 3; ++i) {
              sum[i] += std::clamp((other.rgb[i] >> 3) - (mid.rgb[i] >> 3), -1, 1);
            }
          }
        }
      }
      mid.rgb = sum;
    }
    return mid;
  }
};

// Cache adjacent filtered samples as the fixed-point scaler moves
// from left to right. Divot needs a three-pixel window on each row.
struct Row {
  const Source& source;
  int y;
  int last = -3;
  Pixel left{}, mid{}, right{};

  Pixel at(int x) {
    if (last != x) {
      if (x == last + 1) {
        left = mid;
        mid = right;
      } else {
        left = source.filter(x - 1, y);
        mid = source.filter(x, y);
      }
      right = source.filter(x + 1, y);
      last = x;
    }
    auto result = mid;
    if ((source.control & 16) && (left.coverage & mid.coverage & right.coverage) != 7) {
      for (unsigned n = 0; n < 3; ++n) {
        result.rgb[n] = std::clamp(mid.rgb[n], std::min(left.rgb[n], right.rgb[n]),
                                   std::max(left.rgb[n], right.rgb[n]));
      }
    }
    return result;
  }
};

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

void Video::power(bool pal) {
  height_ = pal ? 288 : 240;
  noise_ = 1;
  picture_.fill(0xff000000);
  scanning_.fill(0xff000000);
}

void Video::line(const std::array<std::uint32_t, 16>& vi, std::span<const std::uint8_t> memory,
                 std::span<const std::uint8_t> hidden) {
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
  const Source source{memory, hidden, vi[1] & 0xffffff, vi[2] & 4095, control};
  if (row >= top && row < top + count && left < right && (control & 3) >= 2 && source.width) {
    const bool scale = (control & 0x300) != 0x300;
    const int sy = static_cast<int>((vi[13] >> 16) & 4095) + (row - top) * static_cast<int>(vi[13] & 4095);
    const int fy = scale ? (sy >> 5) & 31 : 0;
    Row first{source, sy >> 10}, second{source, (sy >> 10) + 1};
    const auto vertical = [&](int x) {
      auto colour = first.at(x).rgb;
      if (fy) {
        const auto below = second.at(x).rgb;
        for (unsigned n = 0; n < 3; ++n) {
          colour[n] = lerp(colour[n], below[n], fy);
        }
      }
      return colour;
    };
    int previous = -2;
    std::array<int, 3> a{}, b{};
    for (int x = std::max(0, left); x < std::min(kWidth, right); ++x) {
      const int sx = static_cast<int>((vi[12] >> 16) & 4095) + (x - left) * static_cast<int>(vi[12] & 4095);
      const int base = sx >> 10;
      if (previous != base) {
        a = base == previous + 1 ? b : vertical(base);
        b = vertical(base + 1);
        previous = base;
      }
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

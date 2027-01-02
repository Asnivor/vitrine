// SPDX-License-Identifier: MIT
// Copyright (c) 2020 Themaister
// Derived from: parallel-rdp @ 1cecd042b2619bc505c12bfdc713808386f2b54d parallel-rdp/rdp_device.cpp, shaders/{span_setup.comp,coverage.h,interpolation.h}
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/n64_rdp/processor.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>

namespace vitrine::devices::n64_rdp {

constexpr int signed_field(std::uint64_t value, unsigned width) {
  const unsigned sign = 1u << (width - 1);
  return static_cast<int>((static_cast<unsigned>(value) & (sign * 2 - 1)) ^ sign) - static_cast<int>(sign);
}

struct Edge {
  int x = 0, step = 0;

  static Edge unpack(std::uint64_t word) {
    return {signed_field(word >> 32, 28) >> 1, signed_field(word >> 2, 28) >> 1};
  }

  int at(int dy) const {
    return static_cast<int>(x + static_cast<std::int64_t>(dy) * step);
  }

  int sample(int dy) const {
    // Retain a sticky bit below the eighth-pixel grid.
    const int value = signed_field(static_cast<unsigned>(at(dy)), 27);
    return (value >> 12) | ((value & 4095) != 0);
  }
};

struct Gradient {
  int initial = 0, dx = 0, de = 0, dy = 0;

  int row(int rows, int fraction, bool offset) const {
    auto value = (initial + static_cast<std::int64_t>(rows) * de) & ~511LL;
    if (offset) {
      value += 3LL * (((de & ~511) >> 2) - ((dy & ~511) >> 2));
    }
    value -= static_cast<std::int64_t>(fraction) * ((dx >> 8) & ~1);
    return static_cast<int>(value & ~1023LL);
  }

  int interpolate(int base, int delta, int xoff, int yoff, unsigned shift) const {
    const int value = static_cast<int>(base + static_cast<std::int64_t>(dx & ~31) * delta);
    return (value >> shift) * 4 + xoff * (dx >> shift) + yoff * (dy >> shift);
  }
};

struct Span {
  int left = 1024, right = 0;
  int full_left = 0, full_right = 0;
  std::array<int, 4> lo{}, hi{};
  int origin = 0;
  std::array<int, 8> base{};

  unsigned coverage(int x) const {
    if (x >= full_left && x < full_right) {
      return 255;
    }
    unsigned mask = 0;
    for (unsigned i = 0; i < 4; ++i) {
      const int a = x * 8 + ((i & 1) ? 2 : 0);
      const int b = a + 4;
      mask |= ((a >= lo[i] && a < hi[i] ? 1u : 0u) | (b >= lo[i] && b < hi[i] ? 2u : 0u)) << (i * 2);
    }
    return mask;
  }
};

struct Primitive {
  Edge major, upper, lower;
  int top = 0, middle = 0, bottom = 0;
  bool flip = false, offset = false;
  bool textured = false, shaded = false;
  unsigned tile = 0, levels = 0;
  // R, G, B, A, S, T, W, Z
  std::array<Gradient, 8> attributes{};

  static Primitive triangle(const Command& command) {
    const auto& w = command.words;
    Primitive p;
    p.flip = (w[0] & (1ULL << 55)) != 0;
    p.textured = (command.opcode() & 2) != 0;
    p.shaded = (command.opcode() & 4) != 0;
    p.tile = (w[0] >> 48) & 7;
    p.levels = (w[0] >> 51) & 7;
    p.offset = p.flip == ((w[2] & 0x80000000) != 0);
    p.top = signed_field(w[0], 14);
    p.middle = signed_field(w[0] >> 16, 14);
    p.bottom = signed_field(w[0] >> 32, 14);
    p.major = Edge::unpack(w[2]);
    p.upper = Edge::unpack(w[3]);
    p.lower = Edge::unpack(w[1]);
    unsigned next = 4;
    for (unsigned group = 0; group < 2; ++group) {
      if (!(command.opcode() & (4u >> group))) {
        continue;
      }
      for (unsigned n = 0; n < 4 - group; ++n) {
        const auto component = [&](unsigned i) {
          const unsigned shift = 48 - n * 16;
          const auto hi = (w[next + i] >> shift) & 65535;
          const auto lo = (w[next + i + 2] >> shift) & 65535;
          return static_cast<int>((hi << 16) | lo);
        };
        p.attributes[4 * group + n] = {component(0), component(1), component(4), component(5)};
      }
      next += 8;
    }
    if (command.opcode() & 1) {
      p.attributes[7] = {static_cast<int>(w[next] >> 32), static_cast<int>(w[next]),
                         static_cast<int>(w[next + 1] >> 32), static_cast<int>(w[next + 1])};
    }
    return p;
  }

  static Primitive rectangle(std::uint64_t word) {
    Primitive p;
    p.flip = true;
    p.top = static_cast<int>(word & 4095);
    p.bottom = static_cast<int>((word >> 32) & 4095);
    p.major.x = static_cast<int>((word >> 12) & 4095) << 13;
    p.upper.x = p.lower.x = static_cast<int>((word >> 44) & 4095) << 13;
    return p;
  }

  static Primitive textured_rectangle(const Command& command, bool copy) {
    const auto coords = command.words[1];
    auto p = rectangle(command.words[0]);
    p.tile = (command.words[0] >> 24) & 7;
    p.textured = true;
    if (copy) {
      p.bottom = (p.bottom | 3) + 1;
      p.upper.x = p.lower.x = ((p.lower.x >> 15) + 1) << 15;
    }
    const int ds = signed_field(coords >> 16, 16) * 2048;
    const int dt = signed_field(coords, 16) * 2048;
    auto& s = p.attributes[4];
    auto& t = p.attributes[5];
    s.initial = signed_field(coords >> 48, 16) * 65536;
    t.initial = signed_field(coords >> 32, 16) * 65536;
    if (command.opcode() == 0x24) {
      s.dx = ds;
      t.de = t.dy = dt;
    } else {
      t.dx = dt;
      s.de = s.dy = ds;
    }
    p.attributes[6].initial = 0x7fff0000;
    return p;
  }

  Span span(int y, std::uint64_t scissor) const {
    Span result;
    const int first = std::max(top, static_cast<int>((scissor >> 32) & 4095));
    const int last = std::min(bottom, static_cast<int>(scissor & 4095));
    const int left = static_cast<int>((scissor >> 44) & 4095) * 2;
    const int right = static_cast<int>((scissor >> 12) & 4095) * 2;
    const int start = top & ~3;
    for (unsigned i = 0; i < 4; ++i) {
      const int row = y * 4 + static_cast<int>(i);
      if (row < first || row >= last) {
        continue;
      }
      const auto a = major.sample(row - start);
      const auto b = row < middle ? upper.sample(row - start) : lower.sample(row - middle);
      const int lo = std::max(flip ? a : b, left);
      const int hi = std::min(flip ? b : a, right);
      if (lo < hi) {
        result.lo[i] = lo;
        result.hi[i] = hi;
        result.left = std::min(result.left, lo >> 3);
        result.right = std::max(result.right, (hi + 7) >> 3);
      }
    }
    // Intersect the four subrows once. Their two samples lie at 0,4
    // or 2,6 eighths, and an empty subrow precludes full coverage.
    const int lo = std::max(std::max(result.lo[0], result.lo[2]), std::max(result.lo[1], result.lo[3]) - 2);
    const int hi = std::min(std::min(result.hi[0], result.hi[2]), std::min(result.hi[1], result.hi[3]) - 2);
    result.full_left = (lo + 7) >> 3;
    result.full_right = (hi + 3) >> 3;
    const int anchor = major.at(4 * y - start + (offset ? 3 : 0));
    result.origin = anchor >> 15;
    for (unsigned i = 0; i < attributes.size(); ++i) {
      result.base[i] = attributes[i].row(y - (top >> 2), (anchor >> 7) & 255, offset);
    }
    return result;
  }
};

} // namespace vitrine::devices::n64_rdp

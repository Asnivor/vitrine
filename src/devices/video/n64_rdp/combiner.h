// SPDX-License-Identifier: MIT
// Copyright (c) 2020 Themaister
// Derived from: parallel-rdp @ 1cecd042b2619bc505c12bfdc713808386f2b54d parallel-rdp/shaders/{combiner,texture}.h, rdp_renderer.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/n64_rdp/spans.h"

namespace vitrine::devices::n64_rdp {

using Colour = std::array<int, 4>;

inline Colour unpack(std::uint64_t rgba) {
  return {static_cast<int>((rgba >> 24) & 255), static_cast<int>((rgba >> 16) & 255),
          static_cast<int>((rgba >> 8) & 255), static_cast<int>(rgba & 255)};
}

inline int expand_colour(int value) {
  return signed_field(static_cast<unsigned>(value - 128), 9) + 128;
}

inline int clip_colour(int value) {
  return std::clamp(expand_colour(value), 0, 255);
}

struct Conversion {
  std::array<int, 4> factor{};
  int k4, k5;

  explicit Conversion(std::uint64_t word) : k4((word >> 9) & 511), k5(word & 511) {
    for (unsigned n = 0; n < 4; ++n) {
      factor[n] = signed_field(word >> (45 - 9 * n), 9) * 2 + 1;
    }
  }

  Colour apply(const Colour& sample) const {
    const int u = signed_field(static_cast<unsigned>(sample[0]), 9);
    const int v = signed_field(static_cast<unsigned>(sample[1]), 9);
    const int y = signed_field(static_cast<unsigned>(sample[2]), 9);
    return {y + ((factor[0] * v + 128) >> 8),
            y + ((factor[1] * u + factor[2] * v + 128) >> 8),
            y + ((factor[3] * u + 128) >> 8), y};
  }
};

struct Equation {
  unsigned a, b, c, d;
};

struct Combiner {
  std::array<Equation, 2> rgb{}, alpha{};
  Colour primitive{}, environment{};
  int fraction = 0;
  Conversion conversion;

  Combiner(std::uint64_t config, std::uint64_t prim, std::uint64_t env, std::uint64_t convert = 0)
      : primitive(unpack(prim)), environment(unpack(env)), fraction((prim >> 32) & 255), conversion(convert) {
    const auto field = [config](unsigned shift, unsigned mask) {
      return static_cast<unsigned>(config >> shift) & mask;
    };
    rgb[0] = {field(52, 15), field(28, 15), field(47, 31), field(15, 7)};
    rgb[1] = {field(37, 15), field(24, 15), field(32, 31), field(6, 7)};
    alpha[0] = {field(44, 7), field(12, 7), field(41, 7), field(9, 7)};
    alpha[1] = {field(21, 7), field(3, 7), field(18, 7), field(0, 7)};
  }

  bool uses_second_texel() const {
    // TEXEL0 and TEXEL1 exchange roles in the second combine cycle.
    for (unsigned cycle = 0; cycle < 2; ++cycle) {
      const unsigned input = 2 - cycle;
      const auto uses = [input](const Equation& eq) {
        return eq.a == input || eq.b == input || eq.c == input || eq.d == input;
      };
      if (uses(rgb[cycle]) || uses(alpha[cycle]) || rgb[cycle].c == input + 7) {
        return true;
      }
    }
    return false;
  }

  Colour combine(bool two_cycles, const Colour& shade, const Colour& texel, const Colour& next, int lod) const {
    Colour previous{};
    for (unsigned cycle = two_cycles ? 0 : 1; cycle < 2; ++cycle) {
      const auto& t0 = cycle && two_cycles ? next : texel;
      const auto& t1 = cycle && two_cycles ? texel : next;
      const auto source = [&](unsigned s, unsigned channel) {
        switch (s) {
        case 0: return previous[channel];
        case 1: return t0[channel];
        case 2: return t1[channel];
        case 3: return primitive[channel];
        case 4: return shade[channel];
        case 5: return environment[channel];
        case 6: return 256;
        default: return 0;
        }
      };
      Colour result{};
      for (unsigned n = 0; n < 4; ++n) {
        const auto& eq = n == 3 ? alpha[cycle] : rgb[cycle];
        const int a = expand_colour(source(eq.a, n));
        const int b = n < 3 && eq.b >= 6 ? (eq.b == 7 ? expand_colour(conversion.k4) : 0)
                                        : expand_colour(source(eq.b, n));
        const int d = expand_colour(source(eq.d, n));
        int c = 0;
        if (n == 3) {
          c = eq.c == 6 ? fraction : eq.c == 0 ? lod : source(eq.c, 3);
        } else if (eq.c < 6) {
          c = source(eq.c, n);
        } else if (eq.c >= 7 && eq.c <= 12) {
          c = source(eq.c - 7, 3);
        } else if (eq.c == 13) {
          c = lod;
        } else if (eq.c == 14) {
          c = fraction;
        } else if (eq.c == 15) {
          c = conversion.k5;
        }
        result[n] = (((a - b) * signed_field(static_cast<unsigned>(c), 9) + 128) >> 8) + d;
      }
      previous = result;
    }
    for (auto& component : previous) {
      component = clip_colour(component);
    }
    return previous;
  }
};

} // namespace vitrine::devices::n64_rdp

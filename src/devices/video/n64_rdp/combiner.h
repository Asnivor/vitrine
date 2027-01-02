// SPDX-License-Identifier: MIT
// Copyright (c) 2020 Themaister
// Derived from: parallel-rdp @ 1cecd042b2619bc505c12bfdc713808386f2b54d parallel-rdp/shaders/{combiner,texture}.h, rdp_renderer.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/n64_rdp/spans.h"

#include <utility>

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

// What goes into the equations is laid out in one table for every dot, and each operand is a place in it, looked up
// once.
struct Combiner {
  std::array<Equation, 2> rgb{}, alpha{};
  Conversion conversion;

  Combiner(std::uint64_t config, std::uint64_t prim, std::uint64_t env, std::uint64_t convert = 0)
      : conversion(convert) {
    const auto field = [config](unsigned shift, unsigned mask) {
      return static_cast<unsigned>(config >> shift) & mask;
    };
    rgb[0] = {field(52, 15), field(28, 15), field(47, 31), field(15, 7)};
    rgb[1] = {field(37, 15), field(24, 15), field(32, 31), field(6, 7)};
    alpha[0] = {field(44, 7), field(12, 7), field(41, 7), field(9, 7)};
    alpha[1] = {field(21, 7), field(3, 7), field(18, 7), field(0, 7)};

    const auto primitive = unpack(prim), environment = unpack(env);
    for (unsigned n = 0; n < 4; ++n) {
      constants_[kPrimitive + n] = expand_colour(primitive[n]);
      constants_[kEnvironment + n] = expand_colour(environment[n]);
      constants_[kOne + n] = 256;
    }
    constants_[kFraction] = static_cast<int>((prim >> 32) & 255);
    constants_[kFour] = expand_colour(conversion.k4);
    constants_[kFive] = conversion.k5;
    prepare();
  }

  // After a change of the equations.
  void prepare() {
    for (unsigned cycle = 0; cycle < 2; ++cycle) {
      for (unsigned n = 0; n < 4; ++n) {
        const auto& eq = n == 3 ? alpha[cycle] : rgb[cycle];
        auto& at = places_[cycle][n];
        at.a = place(eq.a, n);
        at.b = n < 3 && eq.b >= 6 ? (eq.b == 7 ? kFour : kZero) : place(eq.b, n);
        at.d = place(eq.d, n);
        if (n == 3) {
          at.c = eq.c == 6 ? kFraction : eq.c == 0 ? kLod : place(eq.c, 3);
        } else {
          at.c = eq.c < 6     ? place(eq.c, n)
                 : eq.c == 6  ? kZero
                 : eq.c <= 12 ? place(eq.c - 7, 3)
                 : eq.c == 13 ? kLod
                 : eq.c == 14 ? kFraction
                 : eq.c == 15 ? kFive
                              : kZero;
        }
      }
    }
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
    auto inputs = constants_;
    for (unsigned n = 0; n < 4; ++n) {
      inputs[kTexel + n] = expand_colour(texel[n]);
      inputs[kNext + n] = expand_colour(next[n]);
      inputs[kShade + n] = expand_colour(shade[n]);
    }
    inputs[kLod] = lod;
    const auto pass = [&](const std::array<Places, 4>& places) {
      Colour result;
      for (unsigned n = 0; n < 4; ++n) {
        const auto& at = places[n];
        const int c = signed_field(static_cast<unsigned>(inputs[at.c]), 9);
        result[n] = (((inputs[at.a] - inputs[at.b]) * c + 128) >> 8) + inputs[at.d];
      }
      return result;
    };
    if (two_cycles) {
      const auto previous = pass(places_[0]);
      for (unsigned n = 0; n < 4; ++n) {
        inputs[kPrevious + n] = expand_colour(previous[n]);
        std::swap(inputs[kTexel + n], inputs[kNext + n]);
      }
    }
    auto result = pass(places_[1]);
    for (auto& component : result) {
      component = clip_colour(component);
    }
    return result;
  }

private:
  enum Place : std::uint8_t {
    kPrevious = 0,
    kTexel = 4,
    kNext = 8,
    kPrimitive = 12,
    kShade = 16,
    kEnvironment = 20,
    kOne = 24,
    kZero = 28,
    kFraction = 29,
    kLod = 30,
    kFour = 31,
    kFive = 32,
    kPlaces = 36,
  };
  struct Places {
    std::uint8_t a, b, c, d;
  };
  static std::uint8_t place(unsigned source, unsigned channel) {
    return static_cast<std::uint8_t>(source < 7 ? 4 * source + channel : unsigned{kZero});
  }

  std::array<int, kPlaces> constants_{};
  std::array<std::array<Places, 4>, 2> places_{};
};

} // namespace vitrine::devices::n64_rdp

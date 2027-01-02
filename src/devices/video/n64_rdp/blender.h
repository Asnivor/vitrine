// SPDX-License-Identifier: MIT
// Copyright (c) 2020 Themaister
// Derived from: parallel-rdp @ 1cecd042b2619bc505c12bfdc713808386f2b54d parallel-rdp/shaders/{blender,combiner,dither}.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/n64_rdp/combiner.h"

namespace vitrine::devices::n64_rdp {

struct Dither {
  unsigned rgb;
  int alpha;

  Dither(unsigned mode, int x, int y, unsigned noise) {
    constexpr unsigned kMatrix[2][16] = {
        {0, 6, 1, 7, 4, 2, 5, 3, 3, 5, 2, 4, 7, 1, 6, 0},
        {0, 4, 1, 5, 4, 0, 5, 1, 3, 7, 2, 6, 7, 3, 6, 2}};
    const unsigned pattern = kMatrix[(mode >> 2) & 1][(y & 3) * 4 + (x & 3)];
    // A threshold of seven disables rounding on that channel.
    rgb = mode < 8 ? pattern * 0x49u : mode < 12 ? noise & 511 : 511;
    switch (mode & 3) {
    case 0: alpha = pattern; break;
    case 1: alpha = 7 - pattern; break;
    case 2: alpha = (noise >> 9) & 7; break;
    default: alpha = 0; break;
    }
  }

  void round(Colour& colour) const {
    for (unsigned n = 0; n < 3; ++n) {
      const int threshold = (rgb >> (n * 3)) & 7;
      if ((colour[n] & 7) > threshold) {
        colour[n] = std::min(255, (colour[n] & 248) + 8);
      }
    }
  }

  int modulate(int value, unsigned& coverage, unsigned modes) const {
    const unsigned expanded = value == 255 ? 256 : static_cast<unsigned>(value);
    unsigned scaled = coverage << 5;
    if (modes & 0x1000) {
      scaled = (coverage * expanded + 4) >> 3;
      coverage = scaled >> 5;
    }
    return std::min(255, (modes & 0x2000) ? static_cast<int>(scaled) : value + alpha);
  }
};

struct Blender {
  Colour blend, fog;
  unsigned modes;

  Colour apply(Colour pixel, const Colour& memory, int shade, bool two, bool enabled, bool wrap) const {
    const std::array<const Colour*, 4> sources{&pixel, &memory, &blend, &fog};
    for (unsigned pass = 0; pass <= static_cast<unsigned>(two); ++pass) {
      const auto fields = modes << (2 * pass);
      const auto& first = *sources[fields >> 30];
      const auto& second = *sources[(fields >> 22) & 3];
      const unsigned a = (fields >> 26) & 3, b = (fields >> 18) & 3;
      const bool last = pass == static_cast<unsigned>(two);
      if (last) {
        if ((modes & 128) && !wrap) {
          return second;
        }
        if (!enabled || (!a && !b && pixel[3] == 255)) {
          return first;
        }
      }
      const int alpha = a == 0 ? pixel[3] : a == 1 ? fog[3] : a == 2 ? shade : 0;
      const int factor = b == 0 ? 255 - alpha : b == 1 ? memory[3] : b == 2 ? 255 : 0;
      int f = alpha >> 3, g = factor >> 3;
      if (b == 1) {
        // Depth-dependent shifts for interpenetrating surfaces remain open.
        f &= 60;
        g |= 3;
      }
      // Approximate the divider table for non-forced final passes.
      const int divisor = !last || (modes & 0x4000) ? 8 : (f >> 2) + (g >> 2) + 1; // in fours
      for (unsigned n = 0; n < 3; ++n) {
        const int sum = first[n] * f + second[n] * (g + 1);
        pixel[n] = (divisor == 8 ? sum >> 5 : sum / (4 * divisor)) & 255;
      }
    }
    return pixel;
  }
};

} // namespace vitrine::devices::n64_rdp

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/tv_decoder/tv_decoder.h"

#include <cstdint>
#include <vector>

namespace vitrine::devices {

// The picture of a machine that makes red, green and blue and has an encoder to composite behind them (most consoles),
// as a television shows it. Cosmetic, as the decoder is.
//
// The carrier starts every frame alike, so nothing crawls. Where the carrier and the dots come from one crystal, with a
// whole number of the carrier's cycles in a line, that is as it was.
class RgbTelevision {
public:
  struct Signal {
    bool pal = false;
    // the colour carrier's cycles in a dot, as a fraction
    int carrier = 2;
    int dots = 3;
    double line = 0.0; // and the part of a cycle by which it is further on at each line
    bool operator==(const Signal&) const = default;
  };

  // A picture of 0xAARRGGBB dots, `pitch` of them from line to line. What comes back has no gaps between its lines, and
  // stays until the next call.
  const std::uint32_t* show(const std::uint32_t* picture, int width, int height, int pitch, const Signal& signal);

private:
  TvDecoder decoder_;
  Signal signal_{false, 0, 0}; // that the decoder is set to
  std::vector<float> y_, u_, v_;
  std::vector<std::uint32_t> shown_;
};

} // namespace vitrine::devices

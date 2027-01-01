// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine {

// A picture as it comes out of a file: 0xAARRGGBB, the colours not multiplied by the alpha.
struct Picture {
  int width = 0;
  int height = 0;
  std::vector<std::uint32_t> pixels;
};

// Reads a PNG of any colour type and depth, but not an interlaced one. Of 16 bits it takes the upper 8. Throws
// std::runtime_error for what it can't read.
[[nodiscard]] Picture read_png(std::span<const std::byte> file);

} // namespace vitrine

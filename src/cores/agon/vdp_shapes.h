// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the characters (MIT, licenses/MIT-agon-vdp.txt)
// Copyright (c) 2019-2022 Fabrizio Di Vittorio, for the pointers
//
// Derived from: agon-vdp v2.16.0 video/agon_fonts.h; vdp-gl (the Agon's fork of FabGL 1.0.8) src/images/cursors.h

#pragma once

#include <cstdint>
#include <span>

namespace vitrine::agon {

// The characters as they are at the start: eight bytes each.
[[nodiscard]] std::span<const std::uint8_t> system_characters();

// A mouse pointer that the drawing library has, a byte for each pixel (AABBGGRR).
struct PointerShape {
  int hot_x = 0;
  int hot_y = 0;
  int width = 0;
  int height = 0;
  std::span<const std::uint8_t> pixels;
};
[[nodiscard]] std::span<const PointerShape> pointer_shapes();

} // namespace vitrine::agon

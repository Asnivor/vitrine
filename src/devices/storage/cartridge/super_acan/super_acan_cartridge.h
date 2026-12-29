// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

inline constexpr std::size_t kLargestSuperAcanCartridge = 0x400000;

// Whether a file begins as a Super A'Can cartridge does, in either order of its bytes: with a stack in the console's
// RAM and a program in the cartridge's first chip. With 2004h bytes or more of it, the mark that the console's own ROM
// looks for has to be at 2000h too.
[[nodiscard]] bool is_super_acan_cartridge(std::span<const std::uint8_t> start);

// A cartridge in the 68000's order of bytes; most images have the two bytes of each word changed over.
[[nodiscard]] std::vector<std::uint8_t> super_acan_in_order(std::span<const std::uint8_t> image);

} // namespace vitrine::devices

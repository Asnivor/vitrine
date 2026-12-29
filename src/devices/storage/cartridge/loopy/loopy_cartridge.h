// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

inline constexpr std::size_t kSmallestLoopyCartridge = 0x1000;
inline constexpr std::size_t kLargestLoopyCartridge = 0x1000000;

// Whether a file begins with a Loopy cartridge's header, in either order of its bytes. `start` is its first 32 bytes
// at least.
[[nodiscard]] bool is_loopy_cartridge(std::span<const std::uint8_t> start);

// A cartridge in the console's order of bytes. Its first word is where its ROM begins, 0E000080h; there are images that
// have the two bytes of each word changed over. Magical Shop has no header at all.
[[nodiscard]] std::vector<std::uint8_t> loopy_in_order(std::span<const std::uint8_t> image);
// How large its battery's memory is, as its header says: a power of two, 8K if it says nothing sensible.
[[nodiscard]] std::size_t loopy_save_size(std::span<const std::uint8_t> rom);

} // namespace vitrine::devices

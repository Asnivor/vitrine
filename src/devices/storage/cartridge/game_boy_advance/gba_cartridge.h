// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

inline constexpr std::size_t kGbaHeaderSize = 0xC0;

// Whether a file begins with a Game Boy Advance cartridge's header: a jump over it, a byte that is always 96h, and the
// sum that the console's BIOS checks. `start` is its first 192 bytes at least.
[[nodiscard]] bool is_gba_cartridge(std::span<const std::uint8_t> start);

} // namespace vitrine::devices

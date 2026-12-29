// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>

namespace vitrine::devices {

// A cartridge of Bandai's Denshi Mangajuku: a program that the console's processor starts, or pictures for the program
// that is running.
enum class MangajukuCartridge : std::uint8_t { None, Game, Design };

// Told by how it begins; `start` has at least the first 48 bytes, `size` is the whole file's.
[[nodiscard]] MangajukuCartridge mangajuku_cartridge(std::span<const std::uint8_t> start, std::uint64_t size);

} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// An Amstrad Plus's cartridge: a RIFF "AMS!" .cpr (cbNN chunks), or a raw .bin of whole 16K banks.
using CpcCartridgeBanks = std::array<std::vector<std::uint8_t>, 32>; // empty: an unpopulated slot

[[nodiscard]] bool is_cpr(std::span<const std::uint8_t> d);
[[nodiscard]] bool is_cpc_banks(std::span<const std::uint8_t> d);
// Throws std::runtime_error on a malformed cartridge, or one with no bank 0 (nothing to execute).
[[nodiscard]] CpcCartridgeBanks read_cpc_cartridge(std::span<const std::uint8_t> d);

// A CPC's sideways (expansion) ROM.
[[nodiscard]] bool is_cpc_rom(std::span<const std::uint8_t> d);
[[nodiscard]] std::string cpc_rom_name(std::span<const std::uint8_t> d); // its first RSX name

} // namespace vitrine::devices

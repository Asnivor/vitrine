// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::cpc {

// ---- Plus cartridges: a RIFF "AMS!" .cpr (cbNN chunks), or a raw .bin of whole 16K banks ----

using CartridgeBanks = std::array<std::vector<std::uint8_t>, 32>;  // empty: an unpopulated slot

[[nodiscard]] bool is_cpr(std::span<const std::uint8_t> d);
[[nodiscard]] bool is_raw_cartridge(std::span<const std::uint8_t> d);
// Throws std::runtime_error on a malformed cartridge, or one with no bank 0 (nothing to execute).
[[nodiscard]] CartridgeBanks read_cartridge(std::span<const std::uint8_t> d);

// ---- AMSDOS files (a file lifted off a disc, with its 128-byte header) ----

[[nodiscard]] bool amsdos_has_header(std::span<const std::uint8_t> d);
[[nodiscard]] std::string amsdos_name(std::span<const std::uint8_t> d);  // "NAME.EXT"
// The file on a fresh DATA-format disc (an extended .dsk), for AMSDOS to load the ordinary way.
[[nodiscard]] std::vector<std::uint8_t> amsdos_to_disk(std::span<const std::uint8_t> file);

// ---- sideways (expansion) ROMs ----

[[nodiscard]] bool is_expansion_rom(std::span<const std::uint8_t> d);
[[nodiscard]] std::string expansion_rom_name(std::span<const std::uint8_t> d);  // its first RSX name

} // namespace vitrine::cores::cpc

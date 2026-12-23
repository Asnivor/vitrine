// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/cartridge/cpc/cpc_cartridge.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::cpc {

// ---- Plus cartridges and sideways ROMs (devices/storage/cartridge/cpc) ----

using CartridgeBanks = devices::CpcCartridgeBanks;
using devices::is_cpr;
[[nodiscard]] inline bool is_raw_cartridge(std::span<const std::uint8_t> d) { return devices::is_cpc_banks(d); }
[[nodiscard]] inline CartridgeBanks read_cartridge(std::span<const std::uint8_t> d) { return devices::read_cpc_cartridge(d); }
[[nodiscard]] inline bool is_expansion_rom(std::span<const std::uint8_t> d) { return devices::is_cpc_rom(d); }
[[nodiscard]] inline std::string expansion_rom_name(std::span<const std::uint8_t> d) { return devices::cpc_rom_name(d); }

// ---- AMSDOS files (a file lifted off a disc, with its 128-byte header) ----

[[nodiscard]] bool amsdos_has_header(std::span<const std::uint8_t> d);
[[nodiscard]] std::string amsdos_name(std::span<const std::uint8_t> d);  // "NAME.EXT"
// The file on a fresh DATA-format disc (an extended .dsk), for AMSDOS to load the ordinary way.
[[nodiscard]] std::vector<std::uint8_t> amsdos_to_disk(std::span<const std::uint8_t> file);

} // namespace vitrine::cores::cpc

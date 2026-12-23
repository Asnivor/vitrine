// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// A cartridge of the PCjr's. Its two slots share the address space from D0000h to EFFFFh and the BIOS looks there for
// programs, so where one goes is the cartridge's business and not the slot's.
struct JrCartridge {
  std::uint32_t address = 0;
  std::vector<std::uint8_t> bytes;
};

// Whether it is a .jrc image with its heading.
[[nodiscard]] bool is_jr_cartridge(std::span<const std::uint8_t> image);

// Reads a .jrc image, whose header gives the address, or the bare contents of the ROMs. Those of 8 or 16 KB repeat
// through the 32 KB that their select line covers. Throws std::runtime_error for anything else.
[[nodiscard]] JrCartridge load_jr_cartridge(std::span<const std::uint8_t> image);

} // namespace vitrine::devices

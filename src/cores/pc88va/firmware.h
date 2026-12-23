// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::pc88va {

// A machine's ROMs, each where the board wants it.
struct RomSet {
  std::vector<std::uint8_t> low;        // ROM 0: 16 banks of 64 KB for E0000, ten of them in the machine
  std::vector<std::uint8_t> high;       // ROM 1: two banks of 64 KB for F0000
  std::vector<std::uint8_t> font;       // 256 KB of kanji, then 64 KB of 8-dot characters
  std::vector<std::uint8_t> dictionary; // 512 KB, for the kanji conversion
  std::vector<std::uint8_t> disk_unit;  // optional: the PC-8801's disk unit's program
  std::vector<std::uint8_t> rhythm;     // optional: the YM2608's drums
};

// `model`: "va" or "va2".
RomSet load_roms(std::string_view model, const emu::CoreCreateParams& params);
std::span<const emu::FirmwareRequirement> firmware_files();

} // namespace vitrine::cores::pc88va

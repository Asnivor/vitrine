// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::x68000 {

enum class Model { X68000, Super, Xvi, X68030 };

[[nodiscard]] Model model_from(std::string_view name);

struct RomSet {
  std::vector<std::uint8_t> characters; // 768 KB
  std::vector<std::uint8_t> ipl;        // 128 KB
  std::vector<std::uint8_t> scsi;       // 8 KB; the X68030's 128 KB, most of it Human68k; or empty
};

[[nodiscard]] std::span<const emu::FirmwareRequirement> firmware_files();
// Throws std::runtime_error naming the file that is missing.
[[nodiscard]] RomSet load_roms(Model model, const emu::CoreCreateParams& params);

} // namespace vitrine::cores::x68000

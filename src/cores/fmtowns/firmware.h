// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/fmtowns/model.h"
#include "emu/core.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::fmtowns {

struct RomSet {
  std::vector<std::uint8_t> system;     // 256 KB
  std::vector<std::uint8_t> dos;        // 512 KB
  std::vector<std::uint8_t> dictionary; // 512 KB
  std::vector<std::uint8_t> font;       // 256 KB
  std::vector<std::uint8_t> font20;     // 512 KB, or empty
  std::vector<std::uint8_t> marty;      // the console's 2 MB more, or empty
};

[[nodiscard]] std::span<const emu::FirmwareRequirement> firmware_files();
// Throws std::runtime_error naming the file that is missing.
[[nodiscard]] RomSet load_roms(const Model& model, const emu::CoreCreateParams& params);

} // namespace vitrine::cores::fmtowns

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstdint>
#include <initializer_list>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::ibmpc {

enum class Model : std::uint8_t { kPc5150, kXt5160 };

[[nodiscard]] Model model_from(std::string_view name);

// A ROM and where the machine has it.
struct RomImage {
  std::uint32_t address = 0;
  std::vector<std::uint8_t> bytes;
};

struct RomSet {
  std::vector<RomImage> images;
  std::vector<std::uint8_t> characters; // the display adapters' 8 KB character generator
};

[[nodiscard]] std::span<const emu::FirmwareRequirement> firmware_files();
// Throws std::runtime_error naming the file that is missing.
[[nodiscard]] RomSet load_roms(Model model, const emu::CoreCreateParams& params);

} // namespace vitrine::cores::ibmpc

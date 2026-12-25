// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/bondwell/roms.h"

#include <cstddef>
#include <optional>
#include <stdexcept>

namespace vitrine::cores::bondwell {

std::vector<std::uint8_t> required_rom(const emu::CoreCreateParams& params, const std::string& id) {
  constexpr std::size_t kSize = 0x1000; // each of the ROMs
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != kSize) {
    throw std::runtime_error("The Bondwell needs its ROM \"" + id + "\": see the firmware manager");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

} // namespace vitrine::cores::bondwell

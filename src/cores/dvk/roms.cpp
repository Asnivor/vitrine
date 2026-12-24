// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/dvk/roms.h"

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitrine::cores::dvk {

std::vector<std::uint8_t> load_rom(const emu::CoreCreateParams& params, const char* id, std::size_t size) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error("This DVK needs its firmware (" + std::string(id) + "): see the firmware manager.");
  }
  return std::move(*rom);
}

} // namespace vitrine::cores::dvk

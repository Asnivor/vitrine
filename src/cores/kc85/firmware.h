// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <span>
#include <string>
#include <string_view>

namespace vitrine::cores::kc85 {

// The CAOS and BASIC ROM files a model and CAOS choice use (empty: not fitted).
struct RomSet {
  std::string caos_c; // CAOS's C000-DFFF page (KC 85/4 and 5 only)
  std::string caos_e; // CAOS's E000-FFFF page
  std::string basic;  // the BASIC ROM at C000-DFFF (KC 85/3 and later)
};

[[nodiscard]] RomSet rom_set(std::string_view model, std::string_view bios);

// The default CAOS choice of a model.
[[nodiscard]] std::string_view default_bios(std::string_view model);

// Every firmware requirement the core declares: the CAOS pages, the BASIC ROMs and the D004's ROM.
[[nodiscard]] std::span<const emu::FirmwareRequirement> firmware();

} // namespace vitrine::cores::kc85

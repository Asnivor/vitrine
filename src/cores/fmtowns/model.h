// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace vitrine::cores::fmtowns {

enum class Processor : std::uint8_t { I80386Dx, I80386Sx, I80486Sx };

// What tells one model from another.
struct Model {
  std::string_view name; // the setting's value
  Processor processor;
  int cpu_hz;
  std::uint16_t machine_id; // ports 30h and 31h
  int megabytes;            // fitted as sold
  int most_megabytes;
  int floppy_drives;
  int cd_sectors_per_second;
  bool marty;     // the console: extra ROMs, no SCSI interface
  bool wait_5e0;  // the first generation's wait register
  bool fast_mode; // port 5ECh
  bool drives_1440;
};

// The IDs are from Tsugaru (src/towns/townsdef/townsdef.h) and MAME (src/mame/fujitsu/fmtowns.cpp).
inline constexpr std::array<Model, 4> kModels{{
    {"towns", Processor::I80386Dx, 16'000'000, 0x0101, 2, 6, 2, 75, false, true, false, false},
    {"ux", Processor::I80386Sx, 16'000'000, 0x0303, 2, 10, 2, 75, false, false, true, true},
    {"marty", Processor::I80386Sx, 16'000'000, 0x4A03, 2, 4, 1, 75, true, false, true, true},
    {"hr", Processor::I80486Sx, 20'000'000, 0x0702, 4, 28, 2, 150, false, false, true, true},
}};

[[nodiscard]] constexpr const Model& model_from(std::string_view name) {
  for (const Model& model : kModels) {
    if (model.name == name) {
      return model;
    }
  }
  return kModels[0];
}

} // namespace vitrine::cores::fmtowns

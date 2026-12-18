// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::adam {

struct Roms {
  std::array<std::uint8_t, 0x800> master{};
  std::array<std::uint8_t, 0x800> keyboard{};
  std::array<std::uint8_t, 0x800> ddp{};
  std::array<std::uint8_t, 0x1000> fdc{};
  std::array<std::uint8_t, 0x800> printer{};
  std::vector<std::uint8_t> os7;
  std::vector<std::uint8_t> boot; // 0xA000: the Z80's boot ROM (ALF/EOS or the R80 dump)
};

// The firmware the core declares, and where each chip's bytes go.
[[nodiscard]] std::span<const emu::FirmwareRequirement> firmware();
// Loads the 6801 ROMs and the Z80's boot/OS7 ROMs from the provider. Throws if a required ROM is missing.
[[nodiscard]] Roms load_roms(const emu::FirmwareProvider& provider);

} // namespace vitrine::cores::adam

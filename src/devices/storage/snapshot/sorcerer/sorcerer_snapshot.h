// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Kevin Thacker, Robbbert
// Derived from: MAME @ db241df3f0 src/mame/exidy/sorcerer_m.cpp (the .snp snapshots)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/snapshot/z80_registers.h"

#include <cstdint>
#include <span>

namespace vitrine::devices {

// An Exidy Sorcerer's .snp: 28 bytes of registers, then all 64K as the CPU saw it.
struct SorcererSnapshot {
  Z80Registers registers;
  std::span<const std::uint8_t> memory; // in the image it was read from
};

[[nodiscard]] bool is_sorcerer_snapshot(std::span<const std::uint8_t> image);
// `image` must be one.
[[nodiscard]] SorcererSnapshot read_sorcerer_snapshot(std::span<const std::uint8_t> image);

} // namespace vitrine::devices

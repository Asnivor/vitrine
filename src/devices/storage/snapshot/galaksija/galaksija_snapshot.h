// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Krzysztof Strzecha, Miodrag Milanovic
// Derived from: MAME @ db241df3f0 galaxy.cpp (the .gal snapshots)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/snapshot/z80_registers.h"

#include <cstdint>
#include <span>

namespace vitrine::devices {

// A Galaksija's .gal: the registers, then the 6K of memory from &2800. There are two layouts, told by their size.
struct GalaksijaSnapshot {
  Z80Registers registers;
  std::span<const std::uint8_t> memory; // in the image it was read from
};

[[nodiscard]] bool is_galaksija_snapshot(std::span<const std::uint8_t> image);
// Throws std::runtime_error.
[[nodiscard]] GalaksijaSnapshot read_galaksija_snapshot(std::span<const std::uint8_t> image);

} // namespace vitrine::devices

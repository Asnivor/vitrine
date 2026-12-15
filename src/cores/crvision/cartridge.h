// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>

namespace vitrine::cores::crvision {

// Expand the two chip selects into the CPU's 32K cartridge window once, on insertion.
void map_cartridge(std::span<const std::uint8_t> image, std::span<std::uint8_t, 32768> window);

} // namespace vitrine::cores::crvision

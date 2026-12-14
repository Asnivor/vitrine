// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::vtech {

// The VTech cassette formats. MAME's vt_cas.cpp turns a .cas image (the bytes the ROM wrote, each bit a short or
// long pulse at 3600 samples a second) into a waveform; here the same waveform becomes pulse periods in 3.5 MHz
// T-states. A .cvz (the VZ emulator's tape file) is the same bytes with its leader and sync already included.
[[nodiscard]] bool is_cvz(std::span<const std::uint8_t> data);
[[nodiscard]] std::vector<devices::TapeBlock> read_vtech_tape(std::span<const std::uint8_t> data, std::string name);

} // namespace vitrine::cores::vtech

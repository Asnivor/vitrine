// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::c64 {

// What the tape slot plays, as pulses in the machine's cycles:
// - a TAP image: its own pulses;
// - a PRG (a program file: its load address, then the bytes): saved to tape as the KERNAL saves it, under
//   its file name (BASIC's own type when it loads at $0801, else a program that loads at its address);
// - a T64 (a container of such files): each file in turn.
// A PRG or T64 is thus LOADed by the C64's own KERNAL from the tape, never put into memory directly (docs/c64.md
// §10, decision 4). Throws std::runtime_error for an image that is none of these.
[[nodiscard]] std::vector<std::uint32_t> tape_pulses(std::span<const std::uint8_t> image, std::string_view name,
                                                     std::uint32_t cpu_hz);

} // namespace vitrine::cores::c64

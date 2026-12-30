// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"
#include "devices/cpu/b6000/b6000.h"

#include <cstdint>
#include <span>

namespace vitrine::cores::b6000 {

inline constexpr int kPeriods = 4; // of the oscillator, for an instruction

// The buttons' two lines: the inputs KB and DIN, which are always there to be read.
inline constexpr int kKeys = 0;
inline constexpr int kDirect = 1;

struct MattelGame {
  handhelds::Game game;
  devices::B6000Model chip = devices::B6000Model::B6100;
  const char* label = ""; // on the chip
  const char* sha1 = "";  // of its program
  // What the chip's strobes and segments light, with what is pressed on DIN.
  handhelds::Game::Outputs (*wire)(std::uint32_t strobes, std::uint32_t segments, std::uint32_t direct) = nullptr;
};

[[nodiscard]] std::span<const MattelGame* const> games();

} // namespace vitrine::cores::b6000

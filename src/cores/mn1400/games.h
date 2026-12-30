// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"
#include "devices/cpu/mn1400/mn1400.h"

#include <cstdint>
#include <span>

namespace vitrine::cores::mn1400 {

// What the chip holds on its pins.
struct Pins {
  std::uint16_t c = 0;
  std::uint8_t d = 0;
  std::uint8_t e = 0;
};
// What it reads.
struct Inputs {
  std::uint32_t a = 0;
  std::uint32_t b = 0;
  std::uint32_t sense = 0;
};

// The buttons and switches that are closed, by line.
using Lines = std::span<const std::uint32_t>;

struct MnGame {
  handhelds::Game game;
  const char* label = ""; // on the chip
  const char* sha1 = "";
  devices::Mn1400Model model = devices::Mn1400Model::Mn1400;
  const char* outputs_label = "mn1400_common1_output.pla"; // Matsushita's own array
  const char* outputs_sha1 = "4fe65af8ee798490ed0bbe6a77d61713a2fb28b4";
  devices::Mn1400Pins pins = devices::kMn1400SmallPackage;
  handhelds::Game::Outputs (*wire)(const Pins& pins) = nullptr;
  Inputs (*read)(const Pins& pins, const Lines& lines) = nullptr;
};

// ---- for the tables ----

[[nodiscard]] inline int loud(bool high) { return high ? handhelds::Game::kSpeakerFull : 0; }

[[nodiscard]] std::span<const MnGame* const> games();

} // namespace vitrine::cores::mn1400

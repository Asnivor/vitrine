// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"
#include "devices/cpu/ucom4/ucom4.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::ucom4 {

// What the chip holds on its ports, A to I.
using Ports = std::array<std::uint32_t, 9>;

struct NecGame {
  handhelds::Game game;
  devices::Ucom4Model chip = devices::Ucom4Model::D557;
  const char* label = ""; // on the chip
  const char* sha1 = "";  // of its program
  // What the ports light, sound and ask for.
  handhelds::Game::Outputs (*wire)(const Ports& ports) = nullptr;
  // Whether the buttons' lines are asked for and all answer on port A; else lines 0 to 2 are the ports A to C.
  bool multiplexed = true;
  int interrupt_line = -1;    // the line of a button on the pin INT
  std::uint32_t off_line = 0; // the output of port D that switches the game off by going low; 0: none
};

[[nodiscard]] std::span<const NecGame* const> games();

} // namespace vitrine::cores::ucom4

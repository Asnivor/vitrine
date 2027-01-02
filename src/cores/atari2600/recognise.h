// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1995-2026 Bradford W. Mott, Stephen Anthony and the Stella Team (GPL-2.0-or-later)
// Derived from: Stella @ c0541eba79 src/emucore/{CartDetector,ControllerDetector,DefProps}.{cxx,hxx}
// Modifications: Copyright (C) 2026 Vitrine contributors.

#pragma once

#include "cores/atari2600/cartridge.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::atari2600 {

// What is plugged into a port.
enum class Controller : std::uint8_t {
  Joystick,
  Paddles,
  Keypad,
  Driving,
  Genesis,
  BoosterGrip,
  ProLine,    // the 7800's joystick with two buttons
  LightGun,   // the 7800's
  TrakBall,   // Atari's CX22 and CX80
  AtariMouse, // the ST's, which the CX80 is too when it is switched to it
  AmigaMouse,
  MindLink, // Atari's headband, which was never sold
  QuadTari, // two joysticks in one port
  SaveKey,  // 32K that keep the scores, as the AtariVox has beside its voice
};

// What a cartridge is and wants, as its image tells it: nothing in a dump says so itself.
struct Recognised {
  Kind kind = Kind::Plain;
  std::size_t games = 1;
  std::array<Controller, 2> controllers{};
  bool swap_ports = false;   // the first player is at the right-hand port
  bool swap_paddles = false; // and with the second paddle of a pair
};

// Throws std::runtime_error for what isn't a cartridge, and for the cartridges with a processor of their own.
[[nodiscard]] Recognised recognise(std::span<const std::uint8_t> image);

} // namespace vitrine::cores::atari2600

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/input/binding.h"

#include <SDL3/SDL.h>

#include <string>
#include <vector>

namespace vitrine::frontend {

// Reads the physical keyboard, mouse buttons and gamepads into a host::HostInput by name.
//   keyboard: SDL scancode names ("Z", "Left Shift", "Return"); a '+' in a name becomes "Plus"
//             ("Keypad Plus") so it can't collide with the chord separator; plus the side-agnostic
//             aliases "Shift", "Ctrl", "Alt", "Gui".
//   gamepads: "Pad<n> A|B|X|Y|Back|Guide|Start|LStick|RStick|LB|RB|Up|Down|Left|Right|LT|RT"
//             and "Pad<n> LStickUp/Down/Left/Right", "Pad<n> RStick...", n from 1: the first that no
//             connected pad has.
//   mouse:    "Mouse Left|Middle|Right|X1|X2".
class SdlHostInput {
public:
  SdlHostInput();
  ~SdlHostInput();
  SdlHostInput(const SdlHostInput&) = delete;
  SdlHostInput& operator=(const SdlHostInput&) = delete;

  // Keeps the gamepad list current (connect / disconnect).
  void handle_event(const SDL_Event& event);

  [[nodiscard]] host::HostInput poll() const;

private:
  void open(SDL_JoystickID id);
  // Gives a joystick that isn't known as a gamepad a gamepad's layout, so that it plays as one.
  void learn(SDL_JoystickID id);

  std::vector<SDL_Gamepad*> pads_; // null: one that was unplugged, whose number the next gets
};

} // namespace vitrine::frontend

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The AMX mouse for the Amstrad CPC, on the joystick port. Its interface turns movement into the joystick's directions:
// each time the computer selects the joystick, a direction is held if the mouse has a step to report that way, and
// letting go of the joystick takes that step off. The three buttons are the joystick's.
class AmxCpcMouse {
public:
  void reset() { *this = {}; }
  // How far it has moved, right and down, and the buttons that are held now.
  void move(int x, int y, bool left, bool middle, bool right);
  void select(bool selected); // the joystick's row of the keyboard
  // Up, down, left, right, and the right, left and middle buttons in bits 0-6; what is held is low.
  [[nodiscard]] std::uint8_t pins() const;

  void sync_state(emu::StateArchive& archive);

private:
  std::int32_t steps_x_ = 0, steps_y_ = 0; // not yet reported
  std::int8_t shown_x_ = 0, shown_y_ = 0;  // the step that is held now: -1, 0 or 1
  bool selected_ = false;
  bool left_ = false, middle_ = false, right_ = false;
};

} // namespace vitrine::devices

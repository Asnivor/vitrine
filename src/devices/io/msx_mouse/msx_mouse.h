// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The MSX's mouse, on a joystick port. Each change of the port's pin 8 puts the next half byte on the four direction
// pins: the horizontal count's upper and lower half, then the vertical's. The buttons are the port's two triggers.
class MsxMouse {
public:
  explicit MsxMouse(std::int64_t clock_hz) : lapse_(clock_hz * 3 / 2000) {}

  void reset();
  // How far it has moved, right and down, and the buttons that are held now.
  void move(int x, int y, bool left, bool right);
  // Pin 8, as the machine drives it.
  void set_strobe(bool high, std::int64_t clock);
  // Pins 1-4 and the two triggers in bits 0-5; a button that is held is low.
  [[nodiscard]] std::uint8_t pins() const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint8_t kLastNibble = 3;

  std::int64_t lapse_; // a program that stops halfway for this long starts again from the first half byte
  std::int64_t strobed_ = 0;
  std::int32_t moved_x_ = 0, moved_y_ = 0; // not yet read
  std::uint8_t count_x_ = 0, count_y_ = 0; // being read
  std::uint8_t nibble_ = kLastNibble;
  bool strobe_ = false, left_ = false, right_ = false;
};

} // namespace vitrine::devices

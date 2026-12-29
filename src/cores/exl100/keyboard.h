// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::exl100 {

// One key of the EXL 100's infrared keyboard: its channel in the 8 x 8 matrix the MC14497 scans
// (row * 8 + bit, 0-61; 62 is the release code) and its legends. The matrix and legends are MAME's
// exelv.cpp input map (X0..X7), checked against the keyboard's AZERTY keycaps.
struct KeySpec {
  int channel = 0;       // matrix channel 0-61
  std::string control;   // controller button name ("Key A", "Key Space"...)
  std::string label;     // the key's main legend
  std::string alt;       // the second (shifted or symbolic) legend; may be empty
  bool modifier = false; // a control key, drawn in the keyboard's second colour
};

// The 61 keys, in channel order (channel 45 is not used).
[[nodiscard]] const std::vector<KeySpec>& matrix_keys();

// The keyboard as it looks on the machine: five rows in the real keyboard's order, key for key,
// left to right, with the arrows at the right of the typing block and wide SPACE, SHIFT and ENTER.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

// The joysticks: a stick, a button and a pad of twelve keys. They send the same channels as the keyboard's keys.
inline constexpr std::array<const char*, 17> kStickContacts = {
    "Up", "Down", "Left", "Right", "Fire", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "#"};
// The channel that a joystick sends with these contacts closed (a bit for each of kStickContacts), -1 for none.
[[nodiscard]] int stick_channel(unsigned contacts);

// The PC keyboard defaults for the keys.
[[nodiscard]] std::map<std::string, std::string> default_bindings();

} // namespace vitrine::cores::exl100

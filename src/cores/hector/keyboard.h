// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::hector {

// The Hector's keyboard: an 8 by 8 key matrix read as nine bytes (ports 0x3800-0x3808; the first
// eight are the keys and joystick directions, the ninth is the emulator's fire and paddle inputs
// read only for their side effects when the ROM reads the joystick row), all active low. MAME's
// hec2hrp.cpp port map gives the matrix positions and the keys' legends; the French machines are
// AZERTY and the Interact differs in three punctuation keys (KEY.1 bits 3, 4 and 6). Joystick 0's
// directions are the arrow keys of MAME's map (the machine's first joystick), joystick 1's the
// keypad, and the paddles are the keyboard's Insert/Delete and Home/End in MAME, exposed here as
// their own buttons.
class Keyboard {
public:
  struct KeyDef {
    int line = 0;
    int bit = 0;
    const char* control = "";
    const char* label = "";
    const char* alt_french = "";
    const char* alt_interact = "";
    bool modifier = false;
    bool sticky = false;
  };

  // Adds every keyboard and joystick control to `controller`. `interact` picks the Interact's
  // punctuation legends for the three keys whose shifted characters differ.
  Keyboard(emu::ControllerDefinition& controller, bool interact);

  // The controller button of matrix line (0-7) and bit (0-7), or -1 if unwired.
  [[nodiscard]] int button(int line, int bit) const {
    return buttons_[static_cast<std::size_t>(line)][static_cast<std::size_t>(bit)];
  }
  [[nodiscard]] bool fire(int player) const { return fire_state_[static_cast<std::size_t>(player & 1)]; }
  [[nodiscard]] bool pot_plus(int player) const { return pot_plus_state_[static_cast<std::size_t>(player & 1)]; }
  [[nodiscard]] bool pot_minus(int player) const { return pot_minus_state_[static_cast<std::size_t>(player & 1)]; }

  // Samples the frame's input into the active-low matrix bytes and joystick controls.
  void sample(const emu::InputFrame& input);
  // Matrix line 0-7, active low: bit clear = pressed.
  [[nodiscard]] std::uint8_t port(int line) const { return ports_[static_cast<std::size_t>(line)]; }

  // The keyboard in the machine's rows, key for key, with the machine's legends.
  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const;

  // The PC bindings, by MAME's hec2hrp.cpp key codes (AZERTY positions).
  static std::map<std::string, std::string> bindings();

private:
  std::array<std::array<int, 8>, 8> buttons_{};
  std::array<int, 2> fire_{};
  std::array<int, 2> pot_plus_{};
  std::array<int, 2> pot_minus_{};
  std::array<std::uint8_t, 8> ports_{};
  std::array<bool, 2> fire_state_{};
  std::array<bool, 2> pot_plus_state_{};
  std::array<bool, 2> pot_minus_state_{};
  bool interact_ = false;
  [[nodiscard]] const KeyDef* find(const char* control) const;
};

} // namespace vitrine::cores::hector

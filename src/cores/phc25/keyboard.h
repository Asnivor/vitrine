// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::phc25 {

// The 65 keys on nine lines of eight contacts, and the two joysticks of the PSG-01 synthesiser.
class Controls {
public:
  static constexpr int kLines = 9;

  // `kana`: the Japanese machine, whose LOCK key is for kana.
  Controls(emu::ControllerDefinition& controller, bool kana, bool joysticks);

  void sample(const emu::InputFrame& input);

  // A line's contacts, low while closed.
  [[nodiscard]] std::uint8_t keys(int line) const {
    return static_cast<std::uint8_t>(~keyboard_.line(static_cast<std::size_t>(line)));
  }
  // A joystick's contacts, low while closed: up, down, left, right and fire.
  [[nodiscard]] std::uint8_t joystick(std::size_t number) const { return joysticks_[number]; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keyboard_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kSticks = 2;
  static constexpr std::size_t kContacts = 5;

  MatrixKeyboard keyboard_;
  bool has_joysticks_;
  std::array<std::size_t, kSticks * kContacts> buttons_{};
  std::array<std::uint8_t, kSticks> joysticks_{0xFF, 0xFF};
};

} // namespace vitrine::cores::phc25

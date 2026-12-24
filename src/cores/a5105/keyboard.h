// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/core.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::a5105 {

// The 70 keys, read as nine columns of eight contacts, and the two joysticks, which take the keyboard's place on its
// eight lines. All are low when closed.
class Keyboard {
public:
  static constexpr std::size_t kJoysticks = 2;

  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input);
  [[nodiscard]] std::uint8_t column(std::size_t index) const;
  // The chosen joystick's stick, and the buttons of both.
  [[nodiscard]] std::uint8_t joystick(std::size_t index) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kContacts = 6;

  MatrixKeyboard matrix_;
  std::array<std::array<std::size_t, kContacts>, kJoysticks> buttons_{};
  std::array<std::uint8_t, kJoysticks> closed_{};
};

} // namespace vitrine::cores::a5105

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>

namespace vitrine::cores::ql {

// Which nation's legends the keys carry. The contacts are the same on every QL.
enum class KeyLegends { English, German, Spanish, Italian, French, Swedish, Finnish };

// The keyboard's 8 x 8 matrix, with the two joystick sockets wired across it.
class Keyboard final : public emu::OnScreenKeyboard {
public:
  // Without `keys`, only the joystick sockets are there: the Thor has a keyboard of its own.
  Keyboard(emu::ControllerDefinition& controller, KeyLegends legends, bool keys = true);

  void update(const emu::InputFrame& input);
  // The rows that the selected columns (the 8049's P1, active high) connect.
  [[nodiscard]] std::uint8_t scan(std::uint8_t columns) const;

  static std::map<std::string, std::string> bindings();
  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override;
  [[nodiscard]] emu::KeyboardStyle keyboard_style() const override { return {"ql"}; }

private:
  KeyLegends legends_;
  bool has_keys_;
  std::array<std::size_t, 64> buttons_{};
  std::array<std::size_t, 10> joysticks_{};
  std::array<std::uint8_t, 8> matrix_{};
};

} // namespace vitrine::cores::ql

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/core.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::apf {

// The console's two hand controllers, each a stick, a keypad of twelve keys and a fire button wired as its EN key, and
// the Imagination Machine's keyboard.
class Controls {
public:
  Controls(emu::ControllerDefinition& controller, bool has_keyboard);

  void sample(const emu::InputFrame& input);

  // The PIAs' port A, where a contact made reads 0. `selected`: port B's low four bits, a 0 for each row read; rows
  // read together are joined.
  [[nodiscard]] std::uint8_t pads(std::uint8_t selected) const;
  // `row`: port B's low three bits.
  [[nodiscard]] std::uint8_t keyboard(std::size_t row) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const;
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kPlayers = 2;
  static constexpr std::size_t kDirections = 4;

  MatrixKeyboard keypads_;
  std::array<std::array<std::size_t, kDirections>, kPlayers> stick_buttons_{};
  std::uint8_t sticks_ = 0; // the row of the stick's contacts, a set bit for each made
  std::optional<MatrixKeyboard> keyboard_;
};

} // namespace vitrine::cores::apf

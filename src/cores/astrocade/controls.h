// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::astrocade {

// The console's keypad of 24 keys and its four hand controls, each a pistol grip with a trigger and, on top, a stick
// that is also a knob to turn.
class Controls {
public:
  static constexpr std::size_t kPlayers = 4;

  explicit Controls(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input);

  // Four columns of six keys; column 0 is the right one.
  [[nodiscard]] std::uint8_t keypad(std::size_t column) const {
    return static_cast<std::uint8_t>(keypad_.line(column));
  }
  // Bits 0-4: up, down, left, right and the trigger.
  [[nodiscard]] std::uint8_t handle(std::size_t player) const { return hands_[player].contacts; }
  // 0 at the left stop, 255 at the right one.
  [[nodiscard]] std::uint8_t knob(std::size_t player) const {
    return static_cast<std::uint8_t>(hands_[player].position);
  }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keypad_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kContacts = 5;
  static constexpr int kCentre = 128;

  struct Hand {
    std::array<std::size_t, kContacts> buttons{};
    std::size_t turn_left = 0;
    std::size_t turn_right = 0;
    std::size_t axis = 0;
    std::uint8_t contacts = 0;
    std::int32_t position = kCentre;
    std::int32_t axis_at = kCentre; // where the axis was: it takes the knob along when it moves
  };

  MatrixKeyboard keypad_;
  std::array<Hand, kPlayers> hands_{};
};

} // namespace vitrine::cores::astrocade

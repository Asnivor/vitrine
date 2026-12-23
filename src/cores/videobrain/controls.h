// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/controller.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::videobrain {

// The 36 keys, the Master Control button, and four joysticks: each two potentiometers and a button.
class Controls {
public:
  static constexpr std::size_t kPlayers = 4;
  static constexpr std::size_t kPots = 2 * kPlayers;

  explicit Controls(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input);

  // The rows that the selected columns bring, on bits 0 to 3; `ninth` selects the column that the video chip drives.
  [[nodiscard]] std::uint8_t keys(std::uint8_t columns, bool ninth) const;
  // A bit for each joystick's button.
  [[nodiscard]] std::uint8_t buttons() const { return buttons_; }
  // X and Y of each joystick in turn, in ohms.
  [[nodiscard]] int resistance(std::size_t pot) const;
  [[nodiscard]] bool master_control() const { return master_control_; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keyboard_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  static constexpr std::int32_t kEnd = 99; // of a potentiometer's travel
  static constexpr std::int32_t kCentre = 50;

  struct Stick {
    std::array<std::size_t, 2> axes{};
    std::array<std::size_t, 2> lower{}; // left, up
    std::array<std::size_t, 2> upper{}; // right, down
    std::size_t button = 0;
    std::array<std::int32_t, 2> position{kCentre, kCentre};
  };

  MatrixKeyboard keyboard_;
  std::size_t master_control_key_ = 0;
  std::array<Stick, kPlayers> sticks_{};
  std::uint8_t buttons_ = 0;
  bool master_control_ = false;
};

} // namespace vitrine::cores::videobrain

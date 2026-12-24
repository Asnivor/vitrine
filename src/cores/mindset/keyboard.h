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

namespace vitrine::cores::mindset {

// What the keyboard's processor can see: eleven rows of keys, the mouse and the joystick, which plug into it.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  void sample(const emu::InputFrame& input);

  // The nine lines that come back, 0 for a contact closed. `select`: the processor's port 1, and port 2 above it.
  // `take`: a read takes the mouse's steps from its counter.
  [[nodiscard]] std::uint16_t scan(std::uint16_t select, bool take);

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kRows = 11;

  MatrixKeyboard matrix_;
  std::array<std::size_t, 6> joystick_{};
  std::array<std::size_t, 2> axes_{};
  std::array<std::size_t, 2> buttons_{};
  std::uint8_t joystick_down_ = 0;
  std::uint8_t buttons_down_ = 0;
  std::array<std::uint8_t, 2> steps_{}; // up and down, and left and right
};

} // namespace vitrine::cores::mindset

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::compucolor {

// The deluxe keyboard, of 117 keys; the smaller ones are the same matrix with fewer.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void power_on() { caps_lock_ = false; }
  void sample(const emu::InputFrame& input);

  // The eight lines from the keyboard while a row is selected, or the modifiers; a closed contact reads 0.
  [[nodiscard]] std::uint8_t row(std::size_t index) const { return static_cast<std::uint8_t>(~keys_.line(index)); }
  [[nodiscard]] std::uint8_t modifiers() const;
  [[nodiscard]] bool reset_pressed() const { return keys_.pressed(reset_key_); }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();
  void sync_state(emu::StateArchive& archive);

private:
  MatrixKeyboard keys_;
  std::size_t reset_key_;
  std::size_t caps_key_;
  bool caps_lock_ = false; // a key that stays down until it is pressed again
  bool caps_held_ = false;
};

} // namespace vitrine::cores::compucolor

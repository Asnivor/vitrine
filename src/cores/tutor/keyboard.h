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

namespace vitrine::cores::tutor {

// The Tutor's and the Pyuuta's 56 keys and two controllers, or the Pyuuta Jr's twelve buttons: eight rows of eight
// contacts, which the first two machines read a bit at a time and the third a row at a time.
class Keyboard {
public:
  // `junior`: the Pyuuta Jr's.
  Keyboard(emu::ControllerDefinition& controller, bool junior);

  void sample(const emu::InputFrame& input);

  // The contacts closed in a row, a set bit for each.
  [[nodiscard]] std::uint8_t row(std::size_t index) const { return down_[index & 7]; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  // Of every control of all the models.
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kRows = 8;
  static constexpr std::size_t kContacts = 6;

  MatrixKeyboard keys_;
  std::array<std::array<std::size_t, kContacts>, 2> controllers_{};
  bool junior_ = false;
  std::array<std::uint8_t, kRows> down_{};
};

} // namespace vitrine::cores::tutor

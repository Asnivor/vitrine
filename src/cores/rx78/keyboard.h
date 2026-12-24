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

namespace vitrine::cores::rx78 {

// The 58 keys on nine rows of eight contacts, and the two joysticks on six rows more.
class Controls {
public:
  static constexpr int kRows = 16;

  explicit Controls(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input);

  // A row's contacts, high while closed. Row 0 is all of them together: is any key down?
  [[nodiscard]] std::uint8_t row(int number) const { return rows_[static_cast<std::size_t>(number)]; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keyboard_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kSticks = 2;
  static constexpr std::size_t kContacts = 6;

  MatrixKeyboard keyboard_;
  std::array<std::size_t, kSticks * kContacts> buttons_{};
  std::array<std::uint8_t, kRows> rows_{};
};

} // namespace vitrine::cores::rx78

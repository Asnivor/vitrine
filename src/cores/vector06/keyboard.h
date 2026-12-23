// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::vector06 {

// The keyboard: eight columns of eight contacts on the first PPI, three keys with a line of their own, and the three
// that work the reset.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }

  // The eight inputs with these columns driven low (clear bits).
  [[nodiscard]] std::uint8_t inputs(std::uint8_t driven) const;
  // Port C's upper bits: СС, УС and РУС/ЛАТ, low while down.
  [[nodiscard]] std::uint8_t modifiers() const;

  // СБР and ВВОД do nothing without БЛК ("lock") beside them.
  [[nodiscard]] bool start_program() const { return matrix_.pressed(lock_) && matrix_.pressed(reset_); }
  [[nodiscard]] bool start_rom() const { return matrix_.pressed(lock_) && matrix_.pressed(load_); }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard matrix_;
  std::size_t shift_;
  std::size_t control_;
  std::size_t cyrillic_;
  std::size_t load_;
  std::size_t lock_;
  std::size_t reset_;
};

} // namespace vitrine::cores::vector06

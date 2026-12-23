// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::pmd85 {

enum class KeyboardLayout : std::uint8_t {
  kPmd85,
  kPmd853, // with a Caps Lock
  kAlfa,
  kMato,
};

// The keyboards. The PMD 85 and the Alfa have the same contacts, sixteen columns of five and two keys with a line of
// their own; the MAŤO has seven columns of seven, a key in all of them and three with lines of their own.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, KeyboardLayout layout);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }

  // Port B of the PMD 85 with a column (0 to 15) selected: a closed contact reads low.
  [[nodiscard]] std::uint8_t column(int index) const;

  // Port B of the MAŤO with these columns driven low (clear bits), and its port C's bits 4 to 6.
  [[nodiscard]] std::uint8_t mato_columns(std::uint8_t driven) const;
  [[nodiscard]] std::uint8_t mato_modifiers() const;

  // The key that works the reset line.
  [[nodiscard]] bool reset() const { return down(reset_); }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  // For every layout: a control has the same host key on all that have it.
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  // A key this keyboard may not have.
  using Key = std::optional<std::size_t>;
  [[nodiscard]] bool down(const Key& key) const { return key.has_value() && matrix_.pressed(*key); }

  MatrixKeyboard matrix_;
  Key shift_;
  Key right_shift_;
  Key stop_;
  Key control_;
  Key end_of_line_;
  Key reset_;
};

} // namespace vitrine::cores::pmd85

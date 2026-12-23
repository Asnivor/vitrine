// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::agat {

// The Agat's keyboard, a unit of its own that sends one KOI-7 code for each key pressed. A key held repeats only while
// ПВТ is down too. РУС and ЛАТ light a lamp and set a line that programs read; the codes stay the same.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void reset();
  // The keys as they are for a frame.
  void sample(const emu::InputFrame& input);
  // The code that a key pressed this frame sends, or that one held repeats.
  [[nodiscard]] std::optional<std::uint8_t> code() const { return code_; }
  [[nodiscard]] bool russian() const { return russian_; }
  // УПР and СБР together.
  [[nodiscard]] bool reset_pressed() const { return reset_pressed_; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kLines = 6; // the codes' high digits

  [[nodiscard]] std::uint8_t shifted(std::uint8_t code) const;

  MatrixKeyboard matrix_;
  std::size_t shift_;
  std::size_t right_shift_;
  std::size_t control_;
  std::size_t repeat_;
  std::size_t russian_key_;
  std::size_t latin_key_;
  std::size_t reset_key_;
  std::array<std::uint32_t, kLines> before_{};
  std::uint8_t held_ = 0; // the code of the key pressed last, or 0
  std::optional<std::uint8_t> code_;
  bool russian_ = false;
  bool reset_pressed_ = false;
};

} // namespace vitrine::cores::agat

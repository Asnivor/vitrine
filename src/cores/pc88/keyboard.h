// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>

namespace vitrine::cores::pc88 {

// NEC direct-scan keyboard. Sample contacts once a frame, retaining the
// mechanical lock states independently of the host keyboard.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller, bool joystick);
  static std::map<std::string, std::string> bindings();
  std::vector<emu::KeyboardRow> layout() const;
  void sample(const emu::InputFrame& input);
  std::uint8_t read(int row) const { return rows_[row]; }
  std::uint8_t directions() const { return stick_ | 0xF0; }
  std::uint8_t triggers() const { return (stick_ >> 4) | 0xFC; }
  bool kana_led() const { return kana_; }
  bool caps_led() const { return caps_; }
  void sync_state(emu::StateArchive& archive);

private:
  std::array<int, 128> buttons_{};
  std::array<std::uint8_t, 16> rows_{};
  std::array<std::size_t, 6> stick_buttons_{};
  bool joystick_;
  std::uint8_t stick_ = 0xFF;
  bool caps_ = false, kana_ = false, caps_held_ = false, kana_held_ = false;
};

} // namespace vitrine::cores::pc88

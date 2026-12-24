// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/x16/smc.h"
#include "emu/core.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::x16 {

// The X16's PS/2 keyboard, of 87 keys: the management controller reads it and passes on each key's number. A key that
// is held repeats, as the keyboard itself has it.
class Keyboard final : public emu::OnScreenKeyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void power_on();
  // Once a frame.
  void update(const emu::InputFrame& input, Smc& smc);

  [[nodiscard]] static std::map<std::string, std::string> bindings();
  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override;
  [[nodiscard]] emu::KeyboardStyle keyboard_style() const override { return {"x16"}; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Button {
    std::size_t control;
    std::uint8_t number;
  };
  [[nodiscard]] bool held(std::uint8_t number) const { return held_[number] != 0; }
  // The controller's own answers to Ctrl and Alt with a third key.
  [[nodiscard]] static Smc::Request chord(std::uint8_t number);

  std::vector<Button> buttons_;
  std::vector<std::uint8_t> held_; // by the key's number
  std::uint8_t repeating_ = 0;     // the last key pressed, while it is held
  int repeat_in_ = 0;              // frames
};

} // namespace vitrine::cores::x16

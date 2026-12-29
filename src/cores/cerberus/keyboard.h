// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cerberus {

// The PC keyboard in the CERBERUS's PS/2 socket. CAT reads it through the PS2Keyboard library, which turns scan
// codes into ASCII with its US key map (PS2Keyboard.cpp); Caps Lock has no effect there, and only Shift changes a
// letter or symbol. Each key that goes down gives one ASCII code (or one of the library's codes for the arrows and
// the keys with none).
class Keys final : public emu::OnScreenKeyboard {
public:
  explicit Keys(emu::ControllerDefinition& controller);

  void release_all();
  // Takes this frame's presses: appends the codes they give to `out` (at most 16) and returns how many.
  std::size_t update(const emu::InputFrame& input, std::array<std::uint8_t, 16>& out);

  [[nodiscard]] static std::map<std::string, std::string> bindings();
  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override;
  [[nodiscard]] emu::KeyboardStyle keyboard_style() const override { return {"x16"}; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Button {
    std::size_t control = 0;
    std::uint8_t plain = 0;   // the code without Shift
    std::uint8_t shifted = 0; // the code with Shift
    bool shift = false;
  };
  std::vector<Button> buttons_;
  std::vector<std::uint8_t> held_; // in the buttons' order
  int shifts_ = 0;
};

} // namespace vitrine::cerberus

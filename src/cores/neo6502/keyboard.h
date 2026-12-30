// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::neo6502 {

// The USB keyboard: its keys as controls, and what it reports, the modifiers' bits and up to six other keys.
class Keyboard final : public emu::OnScreenKeyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  struct Report {
    std::uint8_t modifiers = 0;
    std::array<std::uint8_t, 6> keys{};
    std::size_t count = 0;
  };
  [[nodiscard]] Report read(const emu::InputFrame& input) const;

  [[nodiscard]] static std::map<std::string, std::string> bindings();
  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override;
  [[nodiscard]] emu::KeyboardStyle keyboard_style() const override { return {"x16"}; }

private:
  struct Button {
    std::size_t control;
    std::uint8_t code;
  };
  std::vector<Button> buttons_;
};

} // namespace vitrine::neo6502

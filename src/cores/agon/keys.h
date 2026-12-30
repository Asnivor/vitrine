// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/agon/vdp_keyboard.h"
#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::agon {

// The PC keyboard in the Agon's socket, British as the video processor takes one to be until it is told otherwise.
class Keys final : public emu::OnScreenKeyboard {
public:
  explicit Keys(emu::ControllerDefinition& controller);

  void release_all();
  // Once a frame.
  void update(const emu::InputFrame& input, Keyboard& keyboard);

  [[nodiscard]] static std::map<std::string, std::string> bindings();
  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override;
  [[nodiscard]] emu::KeyboardStyle keyboard_style() const override { return {"x16"}; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Button {
    std::size_t control;
    std::uint8_t code;
    bool extended;
  };
  std::vector<Button> buttons_;
  std::vector<std::uint8_t> held_; // in the buttons' order
};

} // namespace vitrine::agon

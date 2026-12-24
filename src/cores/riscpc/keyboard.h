// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/i8042/at_keyboard.h"
#include "devices/io/ps2_mouse/ps2_mouse.h"
#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::riscpc {

// The PC keyboard and the three-button mouse. The controls have the Archimedes core's names.
class Keyboard final : public emu::OnScreenKeyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  // Once a frame.
  void update(const emu::InputFrame& input);
  // The mouse's movement to come, a few counts at a time so that the pointer moves within the frame; and its buttons, as
  // PS/2 has them.
  struct Movement {
    int x = 0;
    int y = 0; // up
  };
  Movement take_movement(int most);
  [[nodiscard]] std::uint8_t buttons() const { return mouse_buttons_; }

  // Delete held by the machine itself, for a first start (Machine::set_up).
  void hold_delete(bool on) { delete_held_ = on; }
  [[nodiscard]] devices::AtKeyboard& keyboard() { return keyboard_; }
  void sync_state(emu::StateArchive& archive);

  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override;
  [[nodiscard]] emu::KeyboardStyle keyboard_style() const override { return {"riscpc"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override;
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kMostKeys = 112;

  std::array<std::size_t, kMostKeys> controls_{};
  std::array<bool, kMostKeys> down_{};
  std::array<std::size_t, 3> mouse_controls_{};
  std::size_t horizontal_ = 0;
  std::size_t vertical_ = 0;
  devices::AtKeyboard keyboard_{devices::AtKeyboard::Model::kEnhanced};
  int x_ = 0;
  int y_ = 0;
  std::uint8_t mouse_buttons_ = 0;
  bool delete_held_ = false;
};

} // namespace vitrine::cores::riscpc

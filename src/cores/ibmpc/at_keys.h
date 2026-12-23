// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/keyboard_layouts.h"
#include "devices/io/i8042/at_keyboard.h"
#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::cores::ibmpc {

// The keys of the AT's keyboards as controls. The keyboard itself, with its codes and commands, is devices::AtKeyboard,
// which the keyboard controller owns.
class AtKeys final : public emu::OnScreenKeyboard {
public:
  AtKeys(emu::ControllerDefinition& controller, KeyboardKind kind);

  void update(const emu::InputFrame& input, devices::AtKeyboard& keyboard);
  void reset() { down_.fill(false); }
  void sync_state(emu::StateArchive& archive);

  std::vector<emu::KeyboardRow> keyboard_layout() const override { return keyboard_rows(kind_); }
  emu::KeyboardStyle keyboard_style() const override { return {"ibmpc"}; }

private:
  static constexpr std::size_t kMostKeys = 112;
  struct Button {
    std::size_t control = 0;
    std::uint16_t code = 0; // as AtKeyboard numbers them
  };

  KeyboardKind kind_;
  std::array<Button, kMostKeys> buttons_{};
  std::size_t count_ = 0;
  std::array<bool, kMostKeys> down_{};
};

} // namespace vitrine::cores::ibmpc

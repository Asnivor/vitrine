// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/at_keys.h"

#include "devices/io/i8042/scan_codes.h"

#include <span>

namespace vitrine::cores::ibmpc {
namespace {

// The layouts have the PC's scan codes (set 1); the keyboard counts its keys by set 2.
std::uint16_t keyboard_code(int code) {
  if (code == kPrintScreenKey) {
    return devices::AtKeyboard::kPrintScreen;
  }
  if (code == kPauseKey) {
    return devices::AtKeyboard::kPause;
  }
  if (code == 0x41) {
    return 0x83; // F7
  }
  if (code == kSysRqKey) {
    return 0x84;
  }
  const auto wanted = static_cast<std::uint8_t>(code & 0xFF);
  for (int second = 1; second < 0x80; ++second) {
    if (devices::set1_from_set2(static_cast<std::uint8_t>(second)) == wanted) {
      return static_cast<std::uint16_t>(((code & kExtendedKey) != 0 ? 0xE000 : 0) | second);
    }
  }
  return 0;
}

} // namespace

AtKeys::AtKeys(emu::ControllerDefinition& controller, KeyboardKind kind) : kind_(kind) {
  for (const Key& key : keyboard_keys(kind).keys) {
    if (key.code != 0) {
      buttons_.at(count_) = {controller.add_button(key_control(key), "Keyboard"), keyboard_code(key.code)};
      ++count_;
    }
  }
}

void AtKeys::update(const emu::InputFrame& input, devices::AtKeyboard& keyboard) {
  for (std::size_t i = 0; i < count_; ++i) {
    const bool down = input.pressed(buttons_[i].control);
    if (down != down_[i]) {
      down_[i] = down;
      keyboard.key(buttons_[i].code, down);
    }
  }
}

void AtKeys::sync_state(emu::StateArchive& archive) { archive.sync_array("at_keys", std::span(down_)); }

} // namespace vitrine::cores::ibmpc

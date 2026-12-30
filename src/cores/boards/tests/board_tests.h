// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/tests/test_machine.h"

#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::testing {

// Presses keys by their names without the "Key ": "AD 0 2 0 0 DA".
inline void press_keys(TestMachine& machine, std::string_view keys, int hold = 5, int gap = 5) {
  while (!keys.empty()) {
    const auto space = keys.find(' ');
    machine.press({"Key " + std::string(keys.substr(0, space))}, hold, gap);
    keys = space == std::string_view::npos ? std::string_view{} : keys.substr(space + 1);
  }
}

// What the seven-segment digits show, from the left: hexadecimal digits, a space for a dark one and a question mark for
// anything else. The points are left out.
inline std::string digits_shown(TestMachine& machine) {
  constexpr std::array<std::uint8_t, 16> kShapes{0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
                                                 0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};
  auto* memory = machine.session().core().service<emu::MemoryDomains>()->find("Display");
  REQUIRE(memory != nullptr);
  std::string text;
  for (std::uint64_t digit = 0; digit < memory->size(); ++digit) {
    const auto segments = static_cast<std::uint8_t>(memory->peek(digit) & 0x7F);
    char shown = segments == 0 ? ' ' : '?';
    for (std::size_t value = 0; value < kShapes.size(); ++value) {
      // some monitors' decoders leave the tail off the 6 and the 9
      const bool tailless = (value == 6 && segments == 0x7C) || (value == 9 && segments == 0x67);
      if (segments == kShapes[value] || (tailless && shown == '?')) {
        shown = "0123456789AbCdEF"[value];
      }
    }
    text += shown;
  }
  return text;
}

// Whether a program that counts in a byte is running: the byte changes from frame to frame.
inline bool counting(TestMachine& machine, std::uint16_t address) {
  std::set<std::uint8_t> seen;
  for (int frame = 0; frame < 4; ++frame) {
    seen.insert(machine.peek(address));
    machine.run(1);
  }
  return seen.size() > 1;
}

// The controls every board has: each key drawn on it can be pressed there, and is one of the on-screen keyboard's.
inline void check_board(TestMachine& machine) {
  check_controls(machine);
  auto* keyboard = machine.session().core().service<emu::OnScreenKeyboard>();
  REQUIRE(keyboard != nullptr);
  std::set<std::string> drawn;
  for (const auto& key : keyboard->picture_keys()) {
    INFO(key.control);
    CHECK(machine.session().controller().find_button(key.control).has_value());
    CHECK(drawn.insert(key.control).second);
    CHECK(key.x >= 0);
    CHECK(key.y >= 0);
    CHECK(key.width > 0);
    CHECK(key.height > 0);
    CHECK(key.x + key.width <= 1);
    CHECK(key.y + key.height <= 1);
  }
  for (const auto& row : keyboard->keyboard_layout()) {
    for (const auto& key : row.keys) {
      INFO(key.control);
      CHECK((key.control.empty() || drawn.contains(key.control)));
    }
  }
}

} // namespace vitrine::cores::testing

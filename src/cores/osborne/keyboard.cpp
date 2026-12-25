// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/osborne/keyboard.h"

#include "cores/cpm/key_caps.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::osborne {

void Keyboard::add_buttons(emu::ControllerDefinition& controller) {
  for (std::size_t line = 0; line < layout_.keys.size(); ++line) {
    for (std::size_t bit = 0; bit < 8; ++bit) {
      const char* name = layout_.keys[line][bit];
      buttons_[line][bit] = name != nullptr ? static_cast<int>(controller.add_button(name, "Keyboard")) : -1;
    }
  }
}

void Keyboard::press(const emu::InputFrame& input) {
  for (std::size_t line = 0; line < matrix_.size(); ++line) {
    std::uint8_t bits = 0xFF;
    for (std::size_t bit = 0; bit < 8; ++bit) {
      const int button = buttons_[line][bit];
      if (line == layout_.lock_line && bit == layout_.lock_bit) {
        continue; // below
      }
      if (button >= 0 && input.pressed(static_cast<std::size_t>(button))) {
        bits = static_cast<std::uint8_t>(bits & ~(1u << bit));
      }
    }
    matrix_[line] = bits;
  }
  const bool lock = input.pressed(static_cast<std::size_t>(buttons_[layout_.lock_line][layout_.lock_bit]));
  if (lock && !lock_held_) {
    lock_ = !lock_;
  }
  lock_held_ = lock;
  if (lock_) {
    auto& bits = matrix_[layout_.lock_line];
    bits = static_cast<std::uint8_t>(bits & ~(1u << layout_.lock_bit));
  }
}

std::uint8_t Keyboard::read(int lines) const {
  std::uint8_t value = 0xFF;
  for (std::size_t line = 0; line < matrix_.size(); ++line) {
    if ((lines & (1 << line)) != 0) {
      value &= matrix_[line];
    }
  }
  return value;
}

std::vector<std::string> Keyboard::lit() const {
  return lock_ ? std::vector<std::string>{"Key Alpha Lock"} : std::vector<std::string>{};
}

void Keyboard::sync_state(emu::StateArchive& ar) {
  ar.section("keyboard", 1, [&] {
    ar.sync("lock", lock_);
    ar.sync("lock_held", lock_held_);
    ar.sync_array("matrix", std::span(matrix_));
  });
}

// From photographs of the machine. The pad's keys are wired in parallel with the main block's digits, full stop and
// RETURN: the matrix can't tell them apart.
std::vector<emu::KeyboardRow> keyboard_rows() {
  using cpm::gap;
  using cpm::key;
  using cpm::shift;
  std::vector<emu::KeyboardRow> rows(5);
  rows[0].keys = {key("Key Esc", "ESC"),
                  key("Key 1", "1", "!"),
                  key("Key 2", "2", "@"),
                  key("Key 3", "3", "#"),
                  key("Key 4", "4", "$"),
                  key("Key 5", "5", "%"),
                  key("Key 6", "6", "^"),
                  key("Key 7", "7", "&"),
                  key("Key 8", "8", "*"),
                  key("Key 9", "9", "("),
                  key("Key 0", "0", ")"),
                  key("Key Minus", "-", "_"),
                  key("Key Equals", "=", "+"),
                  key("Key Left Bracket", "[", "]"),
                  key("Key Up", cpm::kArrowUp),
                  gap(1.5f),
                  key("Key 7", "7"),
                  key("Key 8", "8"),
                  key("Key 9", "9")};
  rows[1].keys = {key("Key Tab", "TAB", "", 1.5f),
                  key("Key Q", "Q"),
                  key("Key W", "W"),
                  key("Key E", "E"),
                  key("Key R", "R"),
                  key("Key T", "T"),
                  key("Key Y", "Y"),
                  key("Key U", "U"),
                  key("Key I", "I"),
                  key("Key O", "O"),
                  key("Key P", "P"),
                  key("Key Backslash", "\\", "|"),
                  key("Key Apostrophe", "'", "\""),
                  key("Key Left", cpm::kArrowLeft),
                  key("Key Right", cpm::kArrowRight),
                  gap(1.0f),
                  key("Key 4", "4"),
                  key("Key 5", "5"),
                  key("Key 6", "6")};
  rows[2].keys = {shift("Key Ctrl", "CTRL", 1.0f),
                  key("Key Alpha Lock", "ALPHA LOCK"),
                  key("Key A", "A"),
                  key("Key S", "S"),
                  key("Key D", "D"),
                  key("Key F", "F"),
                  key("Key G", "G", "BELL"),
                  key("Key H", "H"),
                  key("Key J", "J"),
                  key("Key K", "K"),
                  key("Key L", "L"),
                  key("Key Semicolon", ";", ":"),
                  key("Key Return", "RETURN", "", 2.0f),
                  key("Key Down", cpm::kArrowDown),
                  gap(1.5f),
                  key("Key 1", "1"),
                  key("Key 2", "2"),
                  key("Key 3", "3")};
  rows[3].indent = 1.0f;
  rows[3].keys = {shift("Key Shift", "SHIFT", 1.5f),
                  key("Key Z", "Z"),
                  key("Key X", "X"),
                  key("Key C", "C"),
                  key("Key V", "V"),
                  key("Key B", "B"),
                  key("Key N", "N"),
                  key("Key M", "M"),
                  key("Key Comma", ",", "<"),
                  key("Key Period", ".", ">"),
                  key("Key Slash", "/", "?"),
                  shift("Key Shift", "SHIFT", 1.5f),
                  gap(2.5f),
                  key("Key 0", "0"),
                  key("Key Period", "."),
                  key("Key Return", "ENTER")};
  rows[4].indent = 3.5f;
  rows[4].keys = {key("Key Space", "", "", 8.0f)};
  for (auto& row : rows) {
    for (auto& cap : row.keys) {
      cap.modifier = false; // every key is the same grey
    }
  }
  return rows;
}

// The Vixen's, without a pad: the row of figures ends with DEL, and FUNC is beside the space bar.
std::vector<emu::KeyboardRow> vixen_keyboard_rows() {
  auto rows = keyboard_rows();
  for (auto& row : rows) {
    const auto pad = std::ranges::find_if(row.keys, [](const emu::KeyCap& cap) { return cap.control.empty(); });
    row.keys.erase(pad, row.keys.end());
  }
  rows[0].keys.push_back(cpm::key("Key Del", "DEL"));
  rows[1].keys.insert(rows[1].keys.end() - 2, cpm::key("Key Left Brace", "{", "}"));
  rows[4].keys.push_back(cpm::key("Key Func", "FUNC", "", 1.5f));
  return rows;
}

} // namespace vitrine::cores::osborne

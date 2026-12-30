// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/terminal_keyboard.h"

#include <algorithm>
#include <span>
#include <string_view>

namespace vitrine::cores {

namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;
constexpr int kRepeatDelay = 30; // frames
constexpr int kRepeatEvery = 4;

struct Characters {
  std::string_view control;
  std::uint8_t plain;
  std::uint8_t shifted;
};
// Every key that isn't a letter.
constexpr Characters kCharacters[] = {
    {"Key 1", '1', '!'},
    {"Key 2", '2', '@'},
    {"Key 3", '3', '#'},
    {"Key 4", '4', '$'},
    {"Key 5", '5', '%'},
    {"Key 6", '6', '^'},
    {"Key 7", '7', '&'},
    {"Key 8", '8', '*'},
    {"Key 9", '9', '('},
    {"Key 0", '0', ')'},
    {"Key -", '-', '_'},
    {"Key =", '=', '+'},
    {"Key `", '`', '~'},
    {"Key [", '[', '{'},
    {"Key ]", ']', '}'},
    {"Key \\", '\\', '|'},
    {"Key ;", ';', ':'},
    {"Key '", '\'', '"'},
    {"Key ,", ',', '<'},
    {"Key .", '.', '>'},
    {"Key /", '/', '?'},
    {"Key Space", ' ', ' '},
    {"Key Esc", 0x1B, 0x1B},
    {"Key Tab", 0x09, 0x09},
    {"Key Backspace", 0x08, 0x08},
    {"Key Return", 0x0D, 0x0D},
    {"Key Line Feed", 0x0A, 0x0A},
    {"Key Del", 0x7F, 0x7F},
    {"Key Up", TerminalKeyboard::kUp, TerminalKeyboard::kUp},
    {"Key Down", TerminalKeyboard::kDown, TerminalKeyboard::kDown},
    {"Key Right", TerminalKeyboard::kRight, TerminalKeyboard::kRight},
    {"Key Left", TerminalKeyboard::kLeft, TerminalKeyboard::kLeft},
};

} // namespace

const std::vector<MatrixRow>& TerminalKeyboard::rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Esc", "ESC", "", "", -1, 0, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", -1, 0, "1"},
        {"Key 2", "2", "@", "", -1, 0, "2"},
        {"Key 3", "3", "#", "", -1, 0, "3"},
        {"Key 4", "4", "$", "", -1, 0, "4"},
        {"Key 5", "5", "%", "", -1, 0, "5"},
        {"Key 6", "6", "^", "", -1, 0, "6"},
        {"Key 7", "7", "&", "", -1, 0, "7"},
        {"Key 8", "8", "*", "", -1, 0, "8"},
        {"Key 9", "9", "(", "", -1, 0, "9"},
        {"Key 0", "0", ")", "", -1, 0, "0"},
        {"Key -", "-", "_", "", -1, 0, "-"},
        {"Key =", "=", "+", "", -1, 0, "="},
        {"Key `", "`", "~", "", -1, 0, "`"},
        {"Key Backspace", "BACK SPACE", "", "", -1, 0, "Backspace", 1.5f, kModifier}}},
      {{{"Key Tab", "TAB", "", "", -1, 0, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "", -1, 0, "Q"},
        {"Key W", "W", "", "", -1, 0, "W"},
        {"Key E", "E", "", "", -1, 0, "E"},
        {"Key R", "R", "", "", -1, 0, "R"},
        {"Key T", "T", "", "", -1, 0, "T"},
        {"Key Y", "Y", "", "", -1, 0, "Y"},
        {"Key U", "U", "", "", -1, 0, "U"},
        {"Key I", "I", "", "", -1, 0, "I"},
        {"Key O", "O", "", "", -1, 0, "O"},
        {"Key P", "P", "", "", -1, 0, "P"},
        {"Key [", "[", "{", "", -1, 0, "["},
        {"Key ]", "]", "}", "", -1, 0, "]"},
        {"Key \\", "\\", "|", "", -1, 0, "\\"},
        {"Key Del", "DEL", "", "", -1, 0, "Delete", 1.0f, kModifier}}},
      {{{"Key Ctrl", "CTRL", "", "", -1, 0, "Left Ctrl, Right Ctrl", 1.75f, kShift},
        {"Key A", "A", "", "", -1, 0, "A"},
        {"Key S", "S", "", "", -1, 0, "S"},
        {"Key D", "D", "", "", -1, 0, "D"},
        {"Key F", "F", "", "", -1, 0, "F"},
        {"Key G", "G", "", "", -1, 0, "G"},
        {"Key H", "H", "", "", -1, 0, "H"},
        {"Key J", "J", "", "", -1, 0, "J"},
        {"Key K", "K", "", "", -1, 0, "K"},
        {"Key L", "L", "", "", -1, 0, "L"},
        {"Key ;", ";", ":", "", -1, 0, ";"},
        {"Key '", "'", "\"", "", -1, 0, "'"},
        {"Key Return", "RETURN", "", "", -1, 0, "Return", 1.75f, kModifier},
        {"Key Line Feed", "LINE FEED", "", "", -1, 0, "PageDown", 1.0f, kModifier}}},
      {{{"Key Caps Lock", "CAPS LOCK", "", "", -1, 0, "CapsLock", 1.0f, kModifier},
        {"Key Shift", "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 1.25f, kShift},
        {"Key Z", "Z", "", "", -1, 0, "Z"},
        {"Key X", "X", "", "", -1, 0, "X"},
        {"Key C", "C", "", "", -1, 0, "C"},
        {"Key V", "V", "", "", -1, 0, "V"},
        {"Key B", "B", "", "", -1, 0, "B"},
        {"Key N", "N", "", "", -1, 0, "N"},
        {"Key M", "M", "", "", -1, 0, "M"},
        {"Key ,", ",", "<", "", -1, 0, ","},
        {"Key .", ".", ">", "", -1, 0, "."},
        {"Key /", "/", "?", "", -1, 0, "/"},
        {"Key Shift", "SHIFT", "", "", -1, 0, "", 1.75f, kShift},
        {"Key Up", "↑", "", "", -1, 0, "Up", 1.0f, kModifier}}},
      {{{"Key Space", "", "", "", -1, 0, "Space", 8.0f},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Left", "←", "", "", -1, 0, "Left", 1.0f, kModifier},
        {"Key Down", "↓", "", "", -1, 0, "Down", 1.0f, kModifier},
        {"Key Right", "→", "", "", -1, 0, "Right", 1.0f, kModifier}},
       3.5f},
  };
  return kRows;
}

TerminalKeyboard::TerminalKeyboard(emu::ControllerDefinition& controller)
    : keys_(controller, rows()), shift_(keys_.key_index("Key Shift")), control_(keys_.key_index("Key Ctrl")),
      caps_lock_(keys_.key_index("Key Caps Lock")) {
  for (char letter = 'A'; letter <= 'Z'; ++letter) {
    characters_.push_back({keys_.key_index(std::string("Key ") + letter),
                           static_cast<std::uint8_t>(letter - 'A' + 'a'), static_cast<std::uint8_t>(letter), true});
  }
  for (const auto& key : kCharacters) {
    characters_.push_back({keys_.key_index(key.control), key.plain, key.shifted, false});
  }
  held_.assign(characters_.size(), 0);
}

void TerminalKeyboard::reset(bool caps_lock) {
  std::ranges::fill(held_, std::uint8_t{0});
  caps_ = caps_lock;
  caps_held_ = false;
  repeating_ = -1;
  frames_ = 0;
}

std::uint8_t TerminalKeyboard::code(const Key& key) const {
  if (keys_.pressed(control_) && key.shifted >= '@' && key.shifted < 0x7F) {
    // the letters and the marks beside them; the shift makes no difference to a letter
    const bool brace = key.shifted == '{' || key.shifted == '|' || key.shifted == '}';
    return static_cast<std::uint8_t>((brace ? key.plain : key.shifted) & 0x1F);
  }
  return keys_.pressed(shift_) || (key.letter && caps_) ? key.shifted : key.plain;
}

std::optional<std::uint8_t> TerminalKeyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  const bool caps_down = keys_.pressed(caps_lock_);
  if (caps_down && !caps_held_) {
    caps_ = !caps_;
  }
  caps_held_ = caps_down;
  std::int32_t pressed = -1;
  for (std::size_t i = 0; i < characters_.size(); ++i) {
    const bool down = keys_.pressed(characters_[i].index);
    // a second key in the same frame has its turn in the next
    if (down && held_[i] == 0 && pressed < 0) {
      pressed = static_cast<std::int32_t>(i);
      held_[i] = 1;
    } else if (!down) {
      held_[i] = 0;
    }
  }
  if (pressed >= 0) {
    repeating_ = pressed;
    frames_ = kRepeatDelay;
    return code(characters_[static_cast<std::size_t>(pressed)]);
  }
  if (repeating_ < 0) {
    return std::nullopt;
  }
  const auto last = static_cast<std::size_t>(repeating_);
  if (held_[last] == 0) {
    repeating_ = -1;
    return std::nullopt;
  }
  if (--frames_ > 0) {
    return std::nullopt;
  }
  frames_ = kRepeatEvery;
  return code(characters_[last]);
}

void TerminalKeyboard::sync_state(emu::StateArchive& archive) {
  archive.section("terminal_keyboard", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync("caps", caps_);
    archive.sync("caps_held", caps_held_);
    archive.sync("repeating", repeating_);
    archive.sync("frames", frames_);
    if (archive.is_reading() && repeating_ >= static_cast<std::int32_t>(characters_.size())) {
      repeating_ = -1; // a damaged file
    }
  });
}

} // namespace vitrine::cores

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/neo6502/keyboard.h"

#include <string_view>
#include <utility>

namespace vitrine::neo6502 {
namespace {

constexpr std::uint8_t kFirstModifier = 0xE0;
constexpr std::uint8_t kSpace = 0x2C;

// Any USB keyboard does. This is a full one without its keypad, with the key that only European ones have by the left
// Shift. The codes are USB's.
struct Key {
  const char* label; // empty: a gap
  const char* cap;   // empty: the label
  const char* alt;
  const char* host;
  std::uint8_t code;
  float width;
  bool sticky = false;
};
using Row = std::vector<Key>;

constexpr float kGap = 0.25F;

const std::vector<Row>& rows() {
  static const std::vector<Row> kRows = {
      {{"Esc", "", "", "Escape", 0x29, 1},
       {"", "", "", "", 0, 1},
       {"F1", "", "", "F1", 0x3A, 1},
       {"F2", "", "", "F2", 0x3B, 1},
       {"F3", "", "", "F3", 0x3C, 1},
       {"F4", "", "", "F4", 0x3D, 1},
       {"", "", "", "", 0, 0.5F},
       {"F5", "", "", "F5", 0x3E, 1},
       {"F6", "", "", "F6", 0x3F, 1},
       {"F7", "", "", "F7", 0x40, 1},
       {"F8", "", "", "F8", 0x41, 1},
       {"", "", "", "", 0, 0.5F},
       {"F9", "", "", "F9", 0x42, 1},
       {"F10", "", "", "F10", 0x43, 1},
       {"F11", "", "", "F11", 0x44, 1},
       {"F12", "", "", "F12", 0x45, 1},
       {"", "", "", "", 0, kGap},
       {"Print Screen", "PrtSc", "", "PrintScreen", 0x46, 1},
       {"Scroll Lock", "ScrLk", "", "ScrollLock", 0x47, 1},
       {"Pause", "", "", "Pause", 0x48, 1}},
      {{"`", "", "~", "`", 0x35, 1},
       {"1", "", "!", "1", 0x1E, 1},
       {"2", "", "@", "2", 0x1F, 1},
       {"3", "", "#", "3", 0x20, 1},
       {"4", "", "$", "4", 0x21, 1},
       {"5", "", "%", "5", 0x22, 1},
       {"6", "", "^", "6", 0x23, 1},
       {"7", "", "&", "7", 0x24, 1},
       {"8", "", "*", "8", 0x25, 1},
       {"9", "", "(", "9", 0x26, 1},
       {"0", "", ")", "0", 0x27, 1},
       {"-", "", "_", "-", 0x2D, 1},
       {"=", "", "+", "=", 0x2E, 1},
       {"Backspace", "Back", "", "Backspace", 0x2A, 2},
       {"", "", "", "", 0, kGap},
       {"Insert", "Ins", "", "Insert", 0x49, 1},
       {"Home", "", "", "Home", 0x4A, 1},
       {"Page Up", "PgUp", "", "PageUp", 0x4B, 1}},
      {{"Tab", "", "", "Tab", 0x2B, 1.5F},
       {"Q", "", "", "Q", 0x14, 1},
       {"W", "", "", "W", 0x1A, 1},
       {"E", "", "", "E", 0x08, 1},
       {"R", "", "", "R", 0x15, 1},
       {"T", "", "", "T", 0x17, 1},
       {"Y", "", "", "Y", 0x1C, 1},
       {"U", "", "", "U", 0x18, 1},
       {"I", "", "", "I", 0x0C, 1},
       {"O", "", "", "O", 0x12, 1},
       {"P", "", "", "P", 0x13, 1},
       {"[", "", "{", "[", 0x2F, 1},
       {"]", "", "}", "]", 0x30, 1},
       {"\\", "", "|", "\\", 0x31, 1.5F},
       {"", "", "", "", 0, kGap},
       {"Delete", "Del", "", "Delete", 0x4C, 1},
       {"End", "", "", "End", 0x4D, 1},
       {"Page Down", "PgDn", "", "PageDown", 0x4E, 1}},
      {{"Caps Lock", "Caps", "", "CapsLock", 0x39, 1.75F, true},
       {"A", "", "", "A", 0x04, 1},
       {"S", "", "", "S", 0x16, 1},
       {"D", "", "", "D", 0x07, 1},
       {"F", "", "", "F", 0x09, 1},
       {"G", "", "", "G", 0x0A, 1},
       {"H", "", "", "H", 0x0B, 1},
       {"J", "", "", "J", 0x0D, 1},
       {"K", "", "", "K", 0x0E, 1},
       {"L", "", "", "L", 0x0F, 1},
       {";", "", ":", ";", 0x33, 1},
       {"'", "", "\"", "'", 0x34, 1},
       {"Enter", "", "", "Return, Keypad Enter", 0x28, 2.25F}},
      {{"Left Shift", "Shift", "", "Left Shift", 0xE1, 1.25F, true},
       {"ISO", "", "", "NonUSBackslash", 0x64, 1},
       {"Z", "", "", "Z", 0x1D, 1},
       {"X", "", "", "X", 0x1B, 1},
       {"C", "", "", "C", 0x06, 1},
       {"V", "", "", "V", 0x19, 1},
       {"B", "", "", "B", 0x05, 1},
       {"N", "", "", "N", 0x11, 1},
       {"M", "", "", "M", 0x10, 1},
       {",", "", "<", ",", 0x36, 1},
       {".", "", ">", ".", 0x37, 1},
       {"/", "", "?", "/", 0x38, 1},
       {"Right Shift", "Shift", "", "Right Shift", 0xE5, 2.75F, true},
       {"", "", "", "", 0, kGap + 1},
       {"Up", "↑", "", "Up", 0x52, 1}},
      {{"Left Ctrl", "Ctrl", "", "Left Ctrl", 0xE0, 1.25F, true},
       {"Left Meta", "Meta", "", "Left GUI", 0xE3, 1.25F, true},
       {"Left Alt", "Alt", "", "Left Alt", 0xE2, 1.25F, true},
       {"Space", " ", "", "Space", 0x2C, 6.25F},
       {"Right Alt", "AltGr", "", "Right Alt", 0xE6, 1.25F, true},
       {"Right Meta", "Meta", "", "Right GUI", 0xE7, 1.25F, true},
       {"Menu", "", "", "Application", 0x65, 1.25F},
       {"Right Ctrl", "Ctrl", "", "Right Ctrl", 0xE4, 1.25F, true},
       {"", "", "", "", 0, kGap},
       {"Left", "←", "", "Left", 0x50, 1},
       {"Down", "↓", "", "Down", 0x51, 1},
       {"Right", "→", "", "Right", 0x4F, 1}},
  };
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) {
  for (const Row& row : rows()) {
    for (const Key& key : row) {
      if (key.code != 0) {
        buttons_.push_back({controller.add_button(std::string("Key ") + key.label, "Keyboard"), key.code});
      }
    }
  }
}

Keyboard::Report Keyboard::read(const emu::InputFrame& input) const {
  Report report;
  for (const Button& button : buttons_) {
    if (!input.pressed(button.control)) {
      continue;
    }
    if (button.code >= kFirstModifier) {
      report.modifiers |= static_cast<std::uint8_t>(1u << (button.code - kFirstModifier));
    } else if (report.count < report.keys.size()) {
      report.keys[report.count++] = button.code;
    }
  }
  return report;
}

std::vector<emu::KeyboardRow> Keyboard::keyboard_layout() const {
  std::vector<emu::KeyboardRow> layout;
  for (const Row& row : rows()) {
    emu::KeyboardRow& out = layout.emplace_back();
    for (const Key& key : row) {
      emu::KeyCap cap;
      cap.width = key.width;
      if (key.code != 0) {
        const std::string_view label = key.label;
        const std::string_view text = key.cap;
        cap.control = "Key " + std::string(label);
        cap.label = text.empty() ? label : text == " " ? std::string_view{} : text;
        cap.alt = key.alt;
        cap.sticky = key.sticky;
        cap.modifier = label.size() > 1 && key.code != kSpace;
      }
      out.keys.push_back(std::move(cap));
    }
  }
  return layout;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> result;
  for (const Row& row : rows()) {
    for (const Key& key : row) {
      if (key.host[0] != 0) {
        result[std::string("Key ") + key.label] = key.host;
      }
    }
  }
  return result;
}

} // namespace vitrine::neo6502

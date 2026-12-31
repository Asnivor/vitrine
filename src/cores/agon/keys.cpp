// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/agon/keys.h"

#include <span>
#include <string_view>
#include <utility>

namespace vitrine::agon {
namespace {

enum class Look : std::uint8_t { kPlain, kModifier, kSticky };

struct Key {
  const char* label; // empty: a gap
  const char* cap;   // empty: the label
  const char* alt;
  const char* host;
  int code; // the scan code of set 2, with E0 before it in the high byte
  float width = 1;
  Look look = Look::kPlain;
};
using Row = std::vector<Key>;

constexpr float kGap = 0.25F;

Key gap(float width) { return {"", "", "", "", 0, width}; }

const std::vector<Row>& rows() {
  using enum Look;
  static const std::vector<Row> kRows = {
      {{"Esc", "", "", "Escape", 0x76, 1, kModifier},
       gap(1),
       {"F1", "", "", "F1", 0x05, 1, kModifier},
       {"F2", "", "", "F2", 0x06, 1, kModifier},
       {"F3", "", "", "F3", 0x04, 1, kModifier},
       {"F4", "", "", "F4", 0x0C, 1, kModifier},
       gap(0.5F),
       {"F5", "", "", "F5", 0x03, 1, kModifier},
       {"F6", "", "", "F6", 0x0B, 1, kModifier},
       {"F7", "", "", "F7", 0x83, 1, kModifier},
       {"F8", "", "", "F8", 0x0A, 1, kModifier},
       gap(0.5F),
       {"F9", "", "", "F9", 0x01, 1, kModifier},
       {"F10", "", "", "F10", 0x09, 1, kModifier},
       {"F11", "", "", "F11", 0x78, 1, kModifier},
       {"F12", "", "", "F12", 0x07, 1, kModifier},
       gap(kGap),
       {"Print Screen", "PrtSc", "", "PrintScreen", 0xE07C, 1, kModifier},
       {"Scroll Lock", "ScrLk", "", "ScrollLock", 0x7E, 1, kModifier},
       {"Pause", "", "", "Pause", 0xE1, 1, kModifier}},
      {{"`", "", "¬", "`", 0x0E},
       {"1", "", "!", "1", 0x16},
       {"2", "", "\"", "2", 0x1E},
       {"3", "", "£", "3", 0x26},
       {"4", "", "$", "4", 0x25},
       {"5", "", "%", "5", 0x2E},
       {"6", "", "^", "6", 0x36},
       {"7", "", "&", "7", 0x3D},
       {"8", "", "*", "8", 0x3E},
       {"9", "", "(", "9", 0x46},
       {"0", "", ")", "0", 0x45},
       {"-", "", "_", "-", 0x4E},
       {"=", "", "+", "=", 0x55},
       {"Backspace", "Back", "", "Backspace", 0x66, 2, kModifier},
       gap(kGap),
       {"Insert", "Ins", "", "Insert", 0xE070, 1, kModifier},
       {"Home", "", "", "Home", 0xE06C, 1, kModifier},
       {"Page Up", "PgUp", "", "PageUp", 0xE07D, 1, kModifier},
       gap(kGap),
       {"Num Lock", "Num", "", "NumLock", 0x77, 1, kModifier},
       {"Keypad /", "/", "", "Keypad /", 0xE04A},
       {"Keypad *", "*", "", "Keypad *", 0x7C},
       {"Keypad -", "-", "", "Keypad -", 0x7B}},
      {{"Tab", "", "", "Tab", 0x0D, 1.5F, kModifier},
       {"Q", "", "", "Q", 0x15},
       {"W", "", "", "W", 0x1D},
       {"E", "", "", "E", 0x24},
       {"R", "", "", "R", 0x2D},
       {"T", "", "", "T", 0x2C},
       {"Y", "", "", "Y", 0x35},
       {"U", "", "", "U", 0x3C},
       {"I", "", "", "I", 0x43},
       {"O", "", "", "O", 0x44},
       {"P", "", "", "P", 0x4D},
       {"[", "", "{", "[", 0x54},
       {"]", "", "}", "]", 0x5B},
       gap(1.5F),
       gap(kGap),
       {"Delete", "Del", "", "Delete", 0xE071, 1, kModifier},
       {"End", "", "", "End", 0xE069, 1, kModifier},
       {"Page Down", "PgDn", "", "PageDown", 0xE07A, 1, kModifier},
       gap(kGap),
       {"Keypad 7", "7", "", "Keypad 7", 0x6C},
       {"Keypad 8", "8", "", "Keypad 8", 0x75},
       {"Keypad 9", "9", "", "Keypad 9", 0x7D},
       {"Keypad +", "+", "", "Keypad +", 0x79}},
      {{"Caps Lock", "Caps", "", "CapsLock", 0x58, 1.75F, kModifier},
       {"A", "", "", "A", 0x1C},
       {"S", "", "", "S", 0x1B},
       {"D", "", "", "D", 0x23},
       {"F", "", "", "F", 0x2B},
       {"G", "", "", "G", 0x34},
       {"H", "", "", "H", 0x33},
       {"J", "", "", "J", 0x3B},
       {"K", "", "", "K", 0x42},
       {"L", "", "", "L", 0x4B},
       {";", "", ":", ";", 0x4C},
       {"'", "", "@", "'", 0x52},
       {"#", "", "~", "\\", 0x5D},
       {"Enter", "", "", "Return", 0x5A, 1.25F, kModifier},
       gap(kGap + 3 + kGap),
       {"Keypad 4", "4", "", "Keypad 4", 0x6B},
       {"Keypad 5", "5", "", "Keypad 5", 0x73},
       {"Keypad 6", "6", "", "Keypad 6", 0x74}},
      {{"Left Shift", "Shift", "", "Left Shift", 0x12, 1.25F, kSticky},
       {"\\", "", "|", "NonUSBackslash", 0x61},
       {"Z", "", "", "Z", 0x1A},
       {"X", "", "", "X", 0x22},
       {"C", "", "", "C", 0x21},
       {"V", "", "", "V", 0x2A},
       {"B", "", "", "B", 0x32},
       {"N", "", "", "N", 0x31},
       {"M", "", "", "M", 0x3A},
       {",", "", "<", ",", 0x41},
       {".", "", ">", ".", 0x49},
       {"/", "", "?", "/", 0x4A},
       {"Right Shift", "Shift", "", "Right Shift", 0x59, 2.75F, kSticky},
       gap(kGap + 1),
       {"Up", "↑", "", "Up", 0xE075, 1, kModifier},
       gap(1 + kGap),
       {"Keypad 1", "1", "", "Keypad 1", 0x69},
       {"Keypad 2", "2", "", "Keypad 2", 0x72},
       {"Keypad 3", "3", "", "Keypad 3", 0x7A},
       {"Keypad Enter", "Enter", "", "Keypad Enter", 0xE05A, 1, kModifier}},
      {{"Left Ctrl", "Ctrl", "", "Left Ctrl", 0x14, 1.25F, kSticky},
       {"Left GUI", "GUI", "", "Left GUI", 0xE01F, 1.25F, kSticky},
       {"Left Alt", "Alt", "", "Left Alt", 0x11, 1.25F, kSticky},
       {"Space", " ", "", "Space", 0x29, 6.25F},
       {"Right Alt", "AltGr", "", "Right Alt", 0xE011, 1.25F, kSticky},
       {"Right GUI", "GUI", "", "Right GUI", 0xE027, 1.25F, kSticky},
       {"Menu", "", "", "Application", 0xE02F, 1.25F, kModifier},
       {"Right Ctrl", "Ctrl", "", "Right Ctrl", 0xE014, 1.25F, kSticky},
       gap(kGap),
       {"Left", "←", "", "Left", 0xE06B, 1, kModifier},
       {"Down", "↓", "", "Down", 0xE072, 1, kModifier},
       {"Right", "→", "", "Right", 0xE074, 1, kModifier},
       gap(kGap),
       {"Keypad 0", "0", "", "Keypad 0", 0x70, 2},
       {"Keypad .", ".", "", "Keypad .", 0x71}},
  };
  return kRows;
}

} // namespace

Keys::Keys(emu::ControllerDefinition& controller) {
  for (const Row& row : rows()) {
    for (const Key& key : row) {
      if (key.code != 0) {
        buttons_.push_back({controller.add_button(std::string("Key ") + key.label, "Keyboard"),
                            static_cast<std::uint8_t>(key.code & 0xFF), key.code > 0xFF});
      }
    }
  }
  held_.resize(buttons_.size());
}

void Keys::release_all() { held_.assign(held_.size(), 0); }

void Keys::update(const emu::InputFrame& input, Keyboard& keyboard) {
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    const Button& button = buttons_[index];
    const std::uint8_t down = input.pressed(button.control) ? 1 : 0;
    if (down != held_[index]) {
      held_[index] = down;
      keyboard.set_key(button.code, button.extended, down != 0);
    }
  }
}

std::vector<emu::KeyboardRow> Keys::keyboard_layout() const {
  std::vector<emu::KeyboardRow> layout;
  for (const Row& row : rows()) {
    emu::KeyboardRow& out = layout.emplace_back();
    for (const Key& key : row) {
      emu::KeyCap cap;
      cap.width = key.width;
      if (key.code != 0) {
        const std::string_view text = key.cap;
        cap.control = "Key " + std::string(key.label);
        cap.label = text.empty() ? std::string_view(key.label) : text == " " ? std::string_view{} : text;
        cap.alt = key.alt;
        cap.sticky = key.look == Look::kSticky;
        cap.modifier = key.look != Look::kPlain;
      }
      out.keys.push_back(std::move(cap));
    }
  }
  return layout;
}

std::map<std::string, std::string> Keys::bindings() {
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

void Keys::sync_state(emu::StateArchive& archive) {
  archive.section("Keys", 1, [&] { archive.sync_array("held", std::span(held_)); });
}

} // namespace vitrine::agon

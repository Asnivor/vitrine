// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/x16/keyboard.h"

#include <span>
#include <string_view>
#include <utility>

namespace vitrine::cores::x16 {
namespace {

// The keys' numbers are IBM's for the enhanced keyboard, which the controller's program and the KERNAL use.
constexpr std::uint8_t kLeftControl = 58;
constexpr std::uint8_t kLeftAlt = 60;
constexpr std::uint8_t kRightAlt = 62;
constexpr std::uint8_t kRightControl = 64;
constexpr std::uint8_t kDelete = 76;
constexpr std::uint8_t kRestore = 124; // Print Screen
constexpr std::uint8_t kPause = 126;
constexpr std::size_t kNumbers = 128;

constexpr int kRepeatDelay = 30; // frames: half a second
constexpr int kRepeatEvery = 5;

struct Key {
  const char* label; // empty: a gap
  const char* cap;   // empty: the label
  const char* alt;
  const char* host;
  std::uint8_t number;
  float width;
  bool sticky = false;
};
using Row = std::vector<Key>;

constexpr float kGap = 0.25F;

const std::vector<Row>& rows() {
  static const std::vector<Row> kRows = {
      {{"Esc", "", "", "Escape", 110, 1},
       {"", "", "", "", 0, 1},
       {"F1", "", "", "F1", 112, 1},
       {"F2", "", "", "F2", 113, 1},
       {"F3", "", "", "F3", 114, 1},
       {"F4", "", "", "F4", 115, 1},
       {"", "", "", "", 0, 0.5F},
       {"F5", "", "", "F5", 116, 1},
       {"F6", "", "", "F6", 117, 1},
       {"F7", "", "", "F7", 118, 1},
       {"F8", "", "", "F8", 119, 1},
       {"", "", "", "", 0, 0.5F},
       {"F9", "", "", "F9", 120, 1},
       {"F10", "", "", "F10", 121, 1},
       {"F11", "", "", "F11", 122, 1},
       {"F12", "", "", "F12", 123, 1},
       {"", "", "", "", 0, kGap},
       {"Restore", "", "", "Keypad 0", kRestore, 1},
       {"40/80 Display", "40/80", "", "ScrollLock", 125, 1},
       {"Run Stop", "Run", "Stop", "Pause", kPause, 1}},
      {{"`", "", "~", "`", 1, 1},
       {"1", "", "!", "1", 2, 1},
       {"2", "", "@", "2", 3, 1},
       {"3", "", "#", "3", 4, 1},
       {"4", "", "$", "4", 5, 1},
       {"5", "", "%", "5", 6, 1},
       {"6", "", "^", "6", 7, 1},
       {"7", "", "&", "7", 8, 1},
       {"8", "", "*", "8", 9, 1},
       {"9", "", "(", "9", 10, 1},
       {"0", "", ")", "0", 11, 1},
       {"-", "", "_", "-", 12, 1},
       {"=", "", "+", "=", 13, 1},
       {"Backspace", "Back", "", "Backspace", 15, 2},
       {"", "", "", "", 0, kGap},
       {"Insert", "Ins", "", "Insert", 75, 1},
       {"Home", "", "Clr", "Home", 80, 1},
       {"Page Up", "PgUp", "", "PageUp", 85, 1}},
      {{"Tab", "", "", "Tab", 16, 1.5F},
       {"Q", "", "", "Q", 17, 1},
       {"W", "", "", "W", 18, 1},
       {"E", "", "", "E", 19, 1},
       {"R", "", "", "R", 20, 1},
       {"T", "", "", "T", 21, 1},
       {"Y", "", "", "Y", 22, 1},
       {"U", "", "", "U", 23, 1},
       {"I", "", "", "I", 24, 1},
       {"O", "", "", "O", 25, 1},
       {"P", "", "", "P", 26, 1},
       {"[", "", "{", "[", 27, 1},
       {"]", "", "}", "]", 28, 1},
       {"\\", "", "|", "\\", 29, 1.5F},
       {"", "", "", "", 0, kGap},
       {"Delete", "Del", "", "Delete", kDelete, 1},
       {"End", "", "", "End", 81, 1},
       {"Page Down", "PgDn", "", "PageDown", 86, 1}},
      {{"Caps Lock", "Caps", "", "CapsLock", 30, 1.75F, true},
       {"A", "", "", "A", 31, 1},
       {"S", "", "", "S", 32, 1},
       {"D", "", "", "D", 33, 1},
       {"F", "", "", "F", 34, 1},
       {"G", "", "", "G", 35, 1},
       {"H", "", "", "H", 36, 1},
       {"J", "", "", "J", 37, 1},
       {"K", "", "", "K", 38, 1},
       {"L", "", "", "L", 39, 1},
       {";", "", ":", ";", 40, 1},
       {"'", "", "\"", "'", 41, 1},
       {"Return", "", "", "Return, Keypad Enter", 43, 2.25F}},
      {{"Left Shift", "Shift", "", "Left Shift", 44, 2.25F, true},
       {"Z", "", "", "Z", 46, 1},
       {"X", "", "", "X", 47, 1},
       {"C", "", "", "C", 48, 1},
       {"V", "", "", "V", 49, 1},
       {"B", "", "", "B", 50, 1},
       {"N", "", "", "N", 51, 1},
       {"M", "", "", "M", 52, 1},
       {",", "", "<", ",", 53, 1},
       {".", "", ">", ".", 54, 1},
       {"/", "", "?", "/", 55, 1},
       {"Right Shift", "Shift", "", "Right Shift", 57, 2.75F, true},
       {"", "", "", "", 0, kGap + 1},
       {"Up", "↑", "", "Up", 83, 1}},
      {{"Left Ctrl", "Ctrl", "", "Left Ctrl", kLeftControl, 1.25F, true},
       {"Left Commander", "X16", "", "Left GUI", 59, 1.25F, true},
       {"Left Alt", "Alt", "", "Left Alt", kLeftAlt, 1.25F, true},
       {"Space", " ", "", "Space", 61, 6.25F},
       {"Right Alt", "AltGr", "", "Right Alt", kRightAlt, 1.25F, true},
       {"Right Commander", "X16", "", "Right GUI", 63, 1.25F, true},
       {"Menu", "", "", "Application", 65, 1.25F},
       {"Right Ctrl", "Ctrl", "", "Right Ctrl", kRightControl, 1.25F, true},
       {"", "", "", "", 0, kGap},
       {"Left", "←", "", "Left", 79, 1},
       {"Down", "↓", "", "Down", 84, 1},
       {"Right", "→", "", "Right", 89, 1}},
  };
  return kRows;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) : held_(kNumbers) {
  for (const Row& row : rows()) {
    for (const Key& key : row) {
      if (key.number != 0) {
        buttons_.push_back({controller.add_button(std::string("Key ") + key.label, "Keyboard"), key.number});
      }
    }
  }
}

void Keyboard::power_on() {
  held_.assign(kNumbers, 0);
  repeating_ = 0;
  repeat_in_ = 0;
}

Smc::Request Keyboard::chord(std::uint8_t number) {
  switch (number) {
  case kDelete:
    return Smc::Request::kReset;
  case kRestore:
    return Smc::Request::kNmi;
  default:
    return Smc::Request::kNone;
  }
}

void Keyboard::update(const emu::InputFrame& input, Smc& smc) {
  for (const Button& button : buttons_) {
    const bool down = input.pressed(button.control);
    if (down == held(button.number)) {
      continue;
    }
    held_[button.number] = down ? 1 : 0;
    const bool with_both = (held(kLeftControl) || held(kRightControl)) && (held(kLeftAlt) || held(kRightAlt));
    if (down && with_both && chord(button.number) != Smc::Request::kNone) {
      smc.ask(chord(button.number));
      continue;
    }
    smc.key(button.number, down);
    if (down) {
      repeating_ = button.number != kPause ? button.number : std::uint8_t{0};
      repeat_in_ = kRepeatDelay;
    } else if (button.number == repeating_) {
      repeating_ = 0;
    }
  }
  if (repeating_ == 0) {
    return;
  }
  --repeat_in_;
  if (repeat_in_ == 0) {
    smc.key(repeating_, true);
    repeat_in_ = kRepeatEvery;
  }
}

std::vector<emu::KeyboardRow> Keyboard::keyboard_layout() const {
  std::vector<emu::KeyboardRow> layout;
  for (const Row& row : rows()) {
    emu::KeyboardRow& out = layout.emplace_back();
    for (const Key& key : row) {
      emu::KeyCap cap;
      cap.width = key.width;
      if (key.number != 0) {
        const std::string_view label = key.label;
        const std::string_view text = key.cap;
        cap.control = "Key " + std::string(label);
        cap.label = text.empty() ? label : text == " " ? std::string_view{} : text;
        cap.alt = key.alt;
        cap.sticky = key.sticky;
        cap.accent = text == "X16";
        cap.modifier = !cap.accent && label.size() > 1 && key.number != 61;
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

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("Keyboard", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync("repeating", repeating_);
    archive.sync("repeat_in", repeat_in_);
  });
}

} // namespace vitrine::cores::x16

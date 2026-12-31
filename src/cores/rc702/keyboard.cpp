// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/rc702/keyboard.h"

#include <algorithm>

namespace vitrine::cores::rc702 {

namespace {

constexpr std::size_t kLock = 52; // its place in the table below

// What a key sends alone and with SHIFT, from the maker's description of the keyboard (RCSL 44-RT2029, figure 5) and
// the CP/M user's guide (figure 3), which says which contact is under a wide key.
struct Codes {
  std::uint8_t plain, shifted;
};
constexpr Codes kCodes[] = {
    {0x7F, 0xFF}, {0x8C, 0x8C}, {0x81, 0xC0}, {0x83, 0x94}, {0x84, 0x95}, {0x8B, 0x99}, {0x8E, 0x9C}, {0x90, 0x9E},
    {0x9A, 0xDA}, {0x8A, 0xCA}, {0xCB, 0xEB}, {0xCC, 0xEC}, {0xC1, 0xE1}, {0xD2, 0xF2}, {0x85, 0xC5}, {0x31, 0x21},
    {0x32, 0x22}, {0x33, 0x23}, {0x34, 0x24}, {0x35, 0x25}, {0x36, 0x26}, {0x37, 0x27}, {0x38, 0x28}, {0x39, 0x29},
    {0x30, 0x5F}, {0x2D, 0x3D}, {0x5E, 0x7E}, {0x88, 0xC8}, {0x98, 0xD8}, {0xD6, 0xF6}, {0xD0, 0xF0}, {0xC6, 0xE6},
    {0xBF, 0xAF}, {0x1B, 0x9B}, {0x89, 0xC9}, {0x71, 0x51}, {0x77, 0x57}, {0x65, 0x45}, {0x72, 0x52}, {0x74, 0x54},
    {0x79, 0x59}, {0x75, 0x55}, {0x69, 0x49}, {0x6F, 0x4F}, {0x70, 0x50}, {0x7D, 0x5D}, {0x3B, 0x2B}, {0x0D, 0x8D},
    {0xB7, 0xA7}, {0xB8, 0xA8}, {0xB9, 0xA9}, {0x0D, 0x8D}, {0x00, 0x00}, {0x61, 0x41}, {0x73, 0x53}, {0x64, 0x44},
    {0x66, 0x46}, {0x67, 0x47}, {0x68, 0x48}, {0x6A, 0x4A}, {0x6B, 0x4B}, {0x6C, 0x4C}, {0x7B, 0x5B}, {0x7C, 0x5C},
    {0x3A, 0x2A}, {0xB4, 0xA4}, {0xB5, 0xA5}, {0xB6, 0xA6}, {0x40, 0x60}, {0x7A, 0x5A}, {0x78, 0x58}, {0x63, 0x43},
    {0x76, 0x56}, {0x62, 0x42}, {0x6E, 0x4E}, {0x6D, 0x4D}, {0x2C, 0x3C}, {0x2E, 0x3E}, {0x2F, 0x3F}, {0xB1, 0xA1},
    {0xB2, 0xA2}, {0xB3, 0xA3}, {0xAC, 0xBC}, {0x20, 0x20}, {0xB0, 0x0F}, {0xAE, 0xBE}, {0xA0, 0xA0}};

} // namespace

const std::vector<MatrixRow>& Keyboard::rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kShift = MatrixKey::kShift;
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Rub Out", "RUB OUT", "", "", 0, 0, "Delete", 1.0f, kModifier},
        {"Key Clear", "CLEAR", "", "", 0, 1, "Page Up", 1.0f, kModifier},
        {"Key Home", "↖", "", "", 0, 2, "Home", 1.0f, kModifier},
        {"Key PA1", "PA1", "", "", 0, 3, "F9", 2.0f, kModifier},
        {"Key PA2", "PA2", "", "", 0, 4, "F10", 2.0f, kModifier},
        {"Key PA3", "PA3", "", "", 0, 5, "Page Down", 2.0f, kModifier},
        {"Key PA4", "PA4", "", "", 0, 6, "End", 2.0f, kModifier},
        {"Key PA5", "PA5", "", "", 0, 7, "Insert", 2.0f, kModifier},
        {"Key Up", "↑", "", "", 1, 0, "Up", 1.0f, kModifier},
        {"Key Down", "↓", "", "", 1, 1, "Down", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key PF5", "PF5", "", "", 1, 2, "F5", 1.0f, kModifier},
        {"Key PF6", "PF6", "", "", 1, 3, "F6", 1.0f, kModifier},
        {"Key PF7", "PF7", "", "", 1, 4, "F7", 1.0f, kModifier},
        {"Key PF8", "PF8", "", "", 1, 5, "F8", 1.0f, kModifier}}},
      {{{"Key Back Tab", "|←", "", "", 1, 6, "Left Alt", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 1, 7, "1"},
        {"Key 2", "2", "\"", "", 2, 0, "2"},
        {"Key 3", "3", "#", "", 2, 1, "3"},
        {"Key 4", "4", "$", "", 2, 2, "4"},
        {"Key 5", "5", "%", "", 2, 3, "5"},
        {"Key 6", "6", "&", "", 2, 4, "6"},
        {"Key 7", "7", "'", "", 2, 5, "7"},
        {"Key 8", "8", "(", "", 2, 6, "8"},
        {"Key 9", "9", ")", "", 2, 7, "9"},
        {"Key 0", "0", "_", "", 3, 0, "0"},
        {"Key -", "-", "=", "", 3, 1, "-"},
        {"Key Arrow", "↑", "ö", "", 3, 2, "="},
        {"Key Left", "←", "", "", 3, 3, "Left, Backspace", 1.0f, kModifier},
        {"Key Right", "→", "", "", 3, 4, "Right", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key PF1", "PF1", "", "", 3, 5, "F1", 1.0f, kModifier},
        {"Key PF2", "PF2", "", "", 3, 6, "F2", 1.0f, kModifier},
        {"Key PF3", "PF3", "", "", 3, 7, "F3", 1.0f, kModifier},
        {"Key PF4", "PF4", "", "", 4, 0, "F4", 1.0f, kModifier}}},
      {{{"Key Esc", "ESC", "", "", 4, 1, "Escape", 1.0f, kModifier},
        {"Key Tab", "→|", "", "", 4, 2, "Tab", 1.0f, kModifier},
        {"Key Q", "Q", "", "", 4, 3, "Q"},
        {"Key W", "W", "", "", 4, 4, "W"},
        {"Key E", "E", "", "", 4, 5, "E"},
        {"Key R", "R", "", "", 4, 6, "R"},
        {"Key T", "T", "", "", 4, 7, "T"},
        {"Key Y", "Y", "", "", 5, 0, "Y"},
        {"Key U", "U", "", "", 5, 1, "U"},
        {"Key I", "I", "", "", 5, 2, "I"},
        {"Key O", "O", "", "", 5, 3, "O"},
        {"Key P", "P", "", "", 5, 4, "P"},
        {"Key Å", "Å", "", "", 5, 5, "["},
        {"Key ;", ";", "+", "", 5, 6, "]"},
        {"Key Return", "↵", "", "", 5, 7, "Return", 1.5f, kModifier},
        {"", "", "", "", -1, 0, "", 1.5f},
        {"Key Keypad 7", "7", "", "", 6, 0, "Keypad 7"},
        {"Key Keypad 8", "8", "", "", 6, 1, "Keypad 8"},
        {"Key Keypad 9", "9", "", "", 6, 2, "Keypad 9"},
        {"Key Keypad Enter", "↵", "", "", 6, 3, "Keypad Enter", 1.0f, kModifier}}},
      {{{"Key Ctrl", "CTRL", "", "", -1, 0, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key Lock", "LOCK", "", "", 6, 4, "CapsLock", 1.0f, kModifier},
        {"Key A", "A", "", "", 6, 5, "A"},
        {"Key S", "S", "", "", 6, 6, "S"},
        {"Key D", "D", "", "", 6, 7, "D"},
        {"Key F", "F", "", "", 7, 0, "F"},
        {"Key G", "G", "", "", 7, 1, "G"},
        {"Key H", "H", "", "", 7, 2, "H"},
        {"Key J", "J", "", "", 7, 3, "J"},
        {"Key K", "K", "", "", 7, 4, "K"},
        {"Key L", "L", "", "", 7, 5, "L"},
        {"Key Æ", "Æ", "", "", 7, 6, ";"},
        {"Key Ø", "Ø", "", "", 7, 7, "'"},
        {"Key :", ":", "*", "", 8, 0, "\\"},
        {"", "", "", "", -1, 0, "", 2.5f},
        {"Key Keypad 4", "4", "", "", 8, 1, "Keypad 4"},
        {"Key Keypad 5", "5", "", "", 8, 2, "Keypad 5"},
        {"Key Keypad 6", "6", "", "", 8, 3, "Keypad 6"}}},
      {{{"Key Shift", "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 1.5f, kShift},
        {"Key Ü", "ü", "ä", "", 8, 4, "`"},
        {"Key Z", "Z", "", "", 8, 5, "Z"},
        {"Key X", "X", "", "", 8, 6, "X"},
        {"Key C", "C", "", "", 8, 7, "C"},
        {"Key V", "V", "", "", 9, 0, "V"},
        {"Key B", "B", "", "", 9, 1, "B"},
        {"Key N", "N", "", "", 9, 2, "N"},
        {"Key M", "M", "", "", 9, 3, "M"},
        {"Key ,", ",", "<", "", 9, 4, ","},
        {"Key .", ".", ">", "", 9, 5, "."},
        {"Key /", "/", "?", "", 9, 6, "/"},
        {"Key Shift", "SHIFT", "", "", -1, 0, "", 1.5f, kShift},
        {"", "", "", "", -1, 0, "", 3.0f},
        {"Key Keypad 1", "1", "", "", 9, 7, "Keypad 1"},
        {"Key Keypad 2", "2", "", "", 10, 0, "Keypad 2"},
        {"Key Keypad 3", "3", "", "", 10, 1, "Keypad 3"},
        {"Key Keypad -", "-", "", "", 10, 2, "Keypad -"}}},
      {{{"", "", "", "", -1, 0, "", 3.0f},
        {"Key Space", " ", "", "", 10, 3, "Space", 8.0f},
        {"", "", "", "", -1, 0, "", 6.0f},
        {"Key Keypad 0", "0", "", "", 10, 4, "Keypad 0", 2.0f},
        {"Key Keypad .", ".", "", "", 10, 5, "Keypad ."},
        {"Key Keypad Space", "SPACE", "", "", 10, 6, "Keypad +"}}}};
  return kRows;
}

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : keys_(controller, rows()), shift_(keys_.key_index("Key Shift")), control_(keys_.key_index("Key Ctrl")) {}

void Keyboard::reset() {
  held_.fill(0);
  capitals_ = false;
  repeating_ = -1;
  wait_ms_ = 0;
  waiting_.fill(0);
  count_ = 0;
}

int Keyboard::code_of(std::size_t key) const {
  const auto& codes = kCodes[key];
  const bool letter = codes.plain >= 'a' && codes.plain <= '}' && codes.shifted == codes.plain - 0x20;
  const int code = keys_.pressed(shift_) || (capitals_ && letter) ? codes.shifted : codes.plain;
  return keys_.pressed(control_) ? code & 0x1F : code;
}

void Keyboard::sample(const emu::InputFrame& input) {
  constexpr int kFrameMs = 20;
  constexpr int kFirstMs = 700; // before a key repeats
  constexpr int kNextMs = 75;
  keys_.sample(input);
  for (std::size_t key = 0; key < std::size(kCodes); ++key) {
    const std::uint32_t bit = 1u << (key % 8);
    const bool down = (keys_.line(key / 8) & bit) != 0;
    const bool was = (held_[key / 8] & bit) != 0;
    held_[key / 8] = down ? held_[key / 8] | bit : held_[key / 8] & ~bit;
    if (!down && repeating_ == static_cast<int>(key)) {
      repeating_ = -1;
    }
    if (!down || was) {
      continue;
    }
    if (key == kLock) {
      capitals_ = !capitals_;
      continue;
    }
    send(code_of(key));
    repeating_ = static_cast<int>(key);
    wait_ms_ = kFirstMs;
  }
  if (repeating_ >= 0) {
    wait_ms_ -= kFrameMs;
    if (wait_ms_ <= 0) {
      wait_ms_ += kNextMs;
      send(code_of(static_cast<std::size_t>(repeating_)));
    }
  }
}

void Keyboard::send(int code) {
  if (count_ < static_cast<int>(waiting_.size())) {
    waiting_[static_cast<std::size_t>(count_++)] = static_cast<std::uint8_t>(code);
  }
}

int Keyboard::take() {
  if (count_ == 0) {
    return -1;
  }
  const int code = waiting_[0];
  std::shift_left(waiting_.begin(), waiting_.end(), 1);
  --count_;
  return code;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync("capitals", capitals_);
    archive.sync("repeating", repeating_);
    archive.sync("wait_ms", wait_ms_);
    archive.sync_array("waiting", std::span(waiting_));
    archive.sync("count", count_);
  });
}

} // namespace vitrine::cores::rc702

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/visual/v1050.cpp and v1050kb.cpp (BSD-3-Clause, copyright-holders Curt Coder)

#include "cores/v1050/keyboard.h"

#include <algorithm>

namespace vitrine::cores::v1050 {

namespace {

constexpr std::size_t kLock = 57; // places in the table below
constexpr std::size_t kNumLock = 89;

// What a key sends alone, with SHIFT and with CTRL. Both together send the CTRL one, and with a key of the top row or
// another that has codes of its own for each, one more than that.
struct Codes {
  std::uint8_t plain, shifted, control;
};
constexpr Codes kCodes[] = {
    {0xC0, 0xC1, 0xC2}, {0xD4, 0xD5, 0xD6}, {0xD8, 0xD9, 0xDA}, {0xDC, 0xDD, 0xDE}, {0xE0, 0xE1, 0xE2},
    {0xE4, 0xE5, 0xE6}, {0xE8, 0xE9, 0xEA}, {0xEC, 0xED, 0xEE}, {0xF0, 0xF1, 0xF2}, {0xFC, 0xFD, 0xFE},
    {0x90, 0x91, 0x92}, {0xF4, 0xF5, 0xF6}, {0xF8, 0xF9, 0xFA}, {0x94, 0x95, 0x96}, {0xC4, 0xC5, 0xC6},
    {0xC8, 0xC9, 0xCA}, {0xCC, 0xCD, 0xCE}, {0xD0, 0xD1, 0xD2}, {0x1B, 0x1B, 0x1B}, {0x31, 0x21, 0x31},
    {0x32, 0x40, 0x00}, {0x33, 0x23, 0x33}, {0x34, 0x24, 0x34}, {0x35, 0x25, 0x35}, {0x36, 0x5E, 0x1E},
    {0x37, 0x26, 0x37}, {0x38, 0x2A, 0x38}, {0x39, 0x28, 0x39}, {0x30, 0x29, 0x30}, {0x2D, 0x5F, 0x1F},
    {0x3D, 0x2B, 0x3D}, {0x60, 0x7E, 0x1E}, {0x08, 0x08, 0x08}, {0x88, 0x89, 0x8A}, {0xB7, 0xB7, 0xB7},
    {0xB8, 0xB8, 0xB8}, {0xB9, 0xB9, 0xB9}, {0xAD, 0xAD, 0xAD}, {0x8C, 0x8D, 0x8E}, {0x71, 0x51, 0x11},
    {0x77, 0x57, 0x17}, {0x65, 0x45, 0x05}, {0x72, 0x52, 0x12}, {0x74, 0x54, 0x14}, {0x79, 0x59, 0x19},
    {0x75, 0x55, 0x15}, {0x69, 0x49, 0x09}, {0x6F, 0x4F, 0x0F}, {0x70, 0x50, 0x10}, {0x5B, 0x7B, 0x1B},
    {0x5D, 0x7D, 0x1D}, {0x7F, 0x7F, 0x7F}, {0xB4, 0xB4, 0xB4}, {0xB5, 0xB5, 0xB5}, {0xB6, 0xB6, 0xB6},
    {0xAC, 0xAC, 0xAC}, {0x00, 0x00, 0x00}, {0x00, 0x00, 0x00}, {0x61, 0x41, 0x01}, {0x73, 0x53, 0x13},
    {0x64, 0x44, 0x04}, {0x66, 0x46, 0x06}, {0x67, 0x47, 0x07}, {0x68, 0x48, 0x08}, {0x6A, 0x4A, 0x0A},
    {0x6B, 0x4B, 0x0B}, {0x6C, 0x4C, 0x0C}, {0x3B, 0x3A, 0x3B}, {0x27, 0x22, 0x27}, {0x5C, 0x7C, 0x1C},
    {0x0D, 0x0D, 0x0D}, {0xB1, 0xB1, 0xB1}, {0xB2, 0xB2, 0xB2}, {0xB3, 0xB3, 0xB3}, {0x83, 0x83, 0x83},
    {0x00, 0x00, 0x00}, {0x7A, 0x5A, 0x1A}, {0x78, 0x58, 0x18}, {0x63, 0x43, 0x03}, {0x76, 0x56, 0x16},
    {0x62, 0x42, 0x02}, {0x6E, 0x4E, 0x0E}, {0x6D, 0x4D, 0x0D}, {0x2C, 0x3C, 0x2C}, {0x2E, 0x3E, 0x2E},
    {0x2F, 0x3F, 0x2F}, {0x00, 0x00, 0x00}, {0x0A, 0x0A, 0x0A}, {0x84, 0x85, 0x86}, {0x00, 0x00, 0x00},
    {0xB0, 0xB0, 0xB0}, {0xAE, 0xAE, 0xAE}, {0x20, 0x20, 0x20}};
constexpr std::uint8_t kFirstOwn = 0x84; // from here on the codes come in fours

} // namespace

const std::vector<MatrixRow>& Keyboard::rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kShift = MatrixKey::kShift;
  static const std::vector<MatrixRow> kRows = {
      {{{"Key Help", "HELP", "", "", 0, 0, "Home", 1.2f, kModifier},
        {"Key F1", "F1", "", "", 0, 1, "F1", 1.2f, kModifier},
        {"Key F2", "F2", "", "", 0, 2, "F2", 1.2f, kModifier},
        {"Key F3", "F3", "", "", 0, 3, "F3", 1.2f, kModifier},
        {"Key F4", "F4", "", "", 0, 4, "F4", 1.2f, kModifier},
        {"Key F5", "F5", "", "", 0, 5, "F5", 1.2f, kModifier},
        {"Key F6", "F6", "", "", 0, 6, "F6", 1.2f, kModifier},
        {"Key F7", "F7", "", "", 0, 7, "F7", 1.2f, kModifier},
        {"Key F8", "F8", "", "", 1, 0, "F8", 1.2f, kModifier},
        {"Key F9", "F9", "", "", 1, 1, "F9", 1.2f, kModifier},
        {"Key F10", "F10", "", "", 1, 2, "F10", 1.2f, kModifier},
        {"Key F11", "F11", "", "", 1, 3, "F11", 1.2f, kModifier},
        {"Key F12", "F12", "", "", 1, 4, "F12", 1.2f, kModifier},
        {"Key F13", "F13", "", "", 1, 5, "Left Alt+3", 1.2f, kModifier},
        {"Key F14", "F14", "", "", 1, 6, "Left Alt+4", 1.2f, kModifier},
        {"Key F15", "F15", "", "", 1, 7, "Left Alt+5", 1.2f, kModifier},
        {"Key F16", "F16", "", "", 2, 0, "Left Alt+6", 1.2f, kModifier},
        {"Key F17", "F17", "", "", 2, 1, "Left Alt+7", 1.2f, kModifier}}},
      {{{"Key Esc", "ESC", "", "", 2, 2, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 2, 3, "1"},
        {"Key 2", "2", "@", "", 2, 4, "2"},
        {"Key 3", "3", "#", "", 2, 5, "3"},
        {"Key 4", "4", "$", "", 2, 6, "4"},
        {"Key 5", "5", "%", "", 2, 7, "5"},
        {"Key 6", "6", "^", "", 3, 0, "6"},
        {"Key 7", "7", "&", "", 3, 1, "7"},
        {"Key 8", "8", "*", "", 3, 2, "8"},
        {"Key 9", "9", "(", "", 3, 3, "9"},
        {"Key 0", "0", ")", "", 3, 4, "0"},
        {"Key -", "-", "_", "", 3, 5, "-"},
        {"Key =", "=", "+", "", 3, 6, "="},
        {"Key `", "`", "~", "", 3, 7, "`"},
        {"Key Back Space", "BS", "", "", 4, 0, "Backspace", 1.0f, kModifier},
        {"Key Break", "BREAK", "", "", 4, 1, "PageUp", 1.5f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Num 7", "7", "", "", 4, 2, "Keypad 7", 1.0f, kModifier},
        {"Key Num 8", "8", "", "", 4, 3, "Keypad 8", 1.0f, kModifier},
        {"Key Num 9", "9", "", "", 4, 4, "Keypad 9", 1.0f, kModifier},
        {"Key Num -", "-", "", "", 4, 5, "Keypad -", 1.0f, kModifier}}},
      {{{"Key Tab", "TAB", "", "", 4, 6, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "", 4, 7, "Q"},
        {"Key W", "W", "", "", 5, 0, "W"},
        {"Key E", "E", "", "", 5, 1, "E"},
        {"Key R", "R", "", "", 5, 2, "R"},
        {"Key T", "T", "", "", 5, 3, "T"},
        {"Key Y", "Y", "", "", 5, 4, "Y"},
        {"Key U", "U", "", "", 5, 5, "U"},
        {"Key I", "I", "", "", 5, 6, "I"},
        {"Key O", "O", "", "", 5, 7, "O"},
        {"Key P", "P", "", "", 6, 0, "P"},
        {"Key [", "[", "{", "", 6, 1, "["},
        {"Key ]", "]", "}", "", 6, 2, "]"},
        {"Key Del", "DEL", "", "", 6, 3, "Delete", 1.5f, kModifier},
        {"", "", "", "", -1, 0, "", 1.5f},
        {"Key Num 4", "4", "", "", 6, 4, "Keypad 4", 1.0f, kModifier},
        {"Key Num 5", "5", "", "", 6, 5, "Keypad 5", 1.0f, kModifier},
        {"Key Num 6", "6", "", "", 6, 6, "Keypad 6", 1.0f, kModifier},
        {"Key Num ,", ",", "", "", 6, 7, "Keypad +", 1.0f, kModifier}}},
      {{{"Key Ctrl", "CTRL", "", "", 7, 0, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key Lock", "LOCK", "", "", 7, 1, "CapsLock", 1.0f, kModifier},
        {"Key A", "A", "", "", 7, 2, "A"},
        {"Key S", "S", "", "", 7, 3, "S"},
        {"Key D", "D", "", "", 7, 4, "D"},
        {"Key F", "F", "", "", 7, 5, "F"},
        {"Key G", "G", "", "", 7, 6, "G"},
        {"Key H", "H", "", "", 7, 7, "H"},
        {"Key J", "J", "", "", 8, 0, "J"},
        {"Key K", "K", "", "", 8, 1, "K"},
        {"Key L", "L", "", "", 8, 2, "L"},
        {"Key ;", ";", ":", "", 8, 3, ";"},
        {"Key '", "'", "\"", "", 8, 4, "'"},
        {"Key \\", "\\", "|", "", 8, 5, "\\"},
        {"Key Return", "RETURN", "", "", 8, 6, "Return", 1.5f, kModifier},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Num 1", "1", "", "", 8, 7, "Keypad 1", 1.0f, kModifier},
        {"Key Num 2", "2", "", "", 9, 0, "Keypad 2", 1.0f, kModifier},
        {"Key Num 3", "3", "", "", 9, 1, "Keypad 3", 1.0f, kModifier},
        {"Key Num Enter", "ENTER", "", "", 9, 2, "Keypad Enter", 1.0f, kModifier}}},
      {{{"Key Left Shift", "SHIFT", "", "", 9, 3, "Left Shift", 2.0f, kShift},
        {"Key Z", "Z", "", "", 9, 4, "Z"},
        {"Key X", "X", "", "", 9, 5, "X"},
        {"Key C", "C", "", "", 9, 6, "C"},
        {"Key V", "V", "", "", 9, 7, "V"},
        {"Key B", "B", "", "", 10, 0, "B"},
        {"Key N", "N", "", "", 10, 1, "N"},
        {"Key M", "M", "", "", 10, 2, "M"},
        {"Key ,", ",", "<", "", 10, 3, ","},
        {"Key .", ".", ">", "", 10, 4, "."},
        {"Key /", "/", "?", "", 10, 5, "/"},
        {"Key Right Shift", "SHIFT", "", "", 10, 6, "Right Shift", 1.5f, kShift},
        {"Key Line Feed", "LF", "", "", 10, 7, "Insert", 1.0f, kModifier},
        {"Key No Scroll", "NO SCRL", "", "", 11, 0, "End", 1.0f, kModifier},
        {"Key Num Lock", "NUM", "", "", 11, 1, "Numlock", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"Key Num 0", "0", "", "", 11, 2, "Keypad 0", 2.0f, kModifier},
        {"Key Num .", ".", "", "", 11, 3, "Keypad .", 2.0f, kModifier}}},
      {{{"", "", "", "", -1, 0, "", 4.0f},
        {"Key Space", " ", "", "", 11, 4, "Space", 8.0f},
        {"", "", "", "", -1, 0, "", 8.5f}}}};
  return kRows;
}

Keyboard::Keyboard(emu::ControllerDefinition& controller)
    : keys_(controller, rows()), left_shift_(keys_.key_index("Key Left Shift")),
      right_shift_(keys_.key_index("Key Right Shift")), control_(keys_.key_index("Key Ctrl")) {}

void Keyboard::reset() {
  held_.fill(0);
  capitals_ = numbers_ = false;
  waiting_.fill(0);
  count_ = 0;
}

int Keyboard::code_of(std::size_t key) const {
  const auto& codes = kCodes[key];
  const bool shift = keys_.pressed(left_shift_) || keys_.pressed(right_shift_);
  if (keys_.pressed(control_)) {
    const bool fours = codes.plain >= kFirstOwn && codes.control != codes.plain;
    return codes.control + (shift && fours ? 1 : 0);
  }
  const bool letter = codes.plain >= 'a' && codes.plain <= 'z';
  return shift || (capitals_ && letter) ? codes.shifted : codes.plain;
}

void Keyboard::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  for (std::size_t key = 0; key < std::size(kCodes); ++key) {
    const std::uint32_t bit = 1u << (key % 8);
    const bool down = (keys_.line(key / 8) & bit) != 0;
    const bool was = (held_[key / 8] & bit) != 0;
    held_[key / 8] = down ? held_[key / 8] | bit : held_[key / 8] & ~bit;
    if (!down || was) {
      continue;
    }
    if (key == kLock) {
      capitals_ = !capitals_;
    } else if (key == kNumLock) {
      constexpr std::uint8_t kDown = 0x81;
      numbers_ = !numbers_;
      send(numbers_ ? kDown : kDown + 1);
    } else if (kCodes[key].plain != 0) {
      send(static_cast<std::uint8_t>(code_of(key)));
    }
  }
}

void Keyboard::send(std::uint8_t code) {
  if (count_ < static_cast<int>(waiting_.size())) {
    waiting_[static_cast<std::size_t>(count_++)] = code;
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
    archive.sync("numbers", numbers_);
    archive.sync_array("waiting", std::span(waiting_));
    archive.sync("count", count_);
  });
}

} // namespace vitrine::cores::v1050

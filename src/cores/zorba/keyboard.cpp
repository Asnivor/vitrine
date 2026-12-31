// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/skeleton/zorbakbd.cpp (BSD-3-Clause, copyright-holders Vas Crabb)

#include "cores/zorba/keyboard.h"

#include <algorithm>
#include <span>
#include <string_view>

namespace vitrine::cores::zorba {

namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

struct Codes {
  std::string_view control;
  std::uint8_t plain;
  std::uint8_t shifted;
  std::uint8_t with_control;
};
// What the keys send, from the tables in the keyboard's own microcontroller. 0xFF: nothing.
constexpr Codes kCodes[] = {
    {"Key F1", 0x80, 0x80, 0x93},    {"Key F2", 0x81, 0x81, 0x94},       {"Key F3", 0x82, 0x82, 0x95},
    {"Key F4", 0x83, 0x83, 0x96},    {"Key F5", 0x84, 0x84, 0x97},       {"Key F6", 0x85, 0x85, 0x98},
    {"Key F7", 0x86, 0x86, 0x99},    {"Key F8", 0x87, 0x87, 0x9A},       {"Key F9", 0x88, 0x88, 0x9B},
    {"Key F10", 0x89, 0x89, 0x9C},   {"Key F11", 0x8A, 0x8A, 0x9D},      {"Key F12", 0x8B, 0x8B, 0x9E},
    {"Key F13", 0x8C, 0x8C, 0x9F},   {"Key F14", 0x8D, 0x8D, 0xA0},      {"Key F15", 0x8E, 0x8E, 0xA1},
    {"Key F16", 0x8F, 0x8F, 0xA2},   {"Key F17", 0x90, 0x90, 0xA3},      {"Key F18", 0x91, 0x91, 0xA4},
    {"Key F19", 0x92, 0x92, 0xA5},   {"Key ~", 0x7E, 0xBA, 0x7E},        {"Key \\", 0x5C, 0x7C, 0x1C},
    {"Key Esc", 0x1B, 0x1B, 0x1B},   {"Key 1", 0x31, 0x21, 0x31},        {"Key 2", 0x32, 0x40, 0x32},
    {"Key 3", 0x33, 0x23, 0x33},     {"Key 4", 0x34, 0x24, 0x34},        {"Key 5", 0x35, 0x25, 0x35},
    {"Key 6", 0x36, 0x5E, 0x36},     {"Key 7", 0x37, 0x26, 0x37},        {"Key 8", 0x38, 0x2A, 0x38},
    {"Key 9", 0x39, 0x28, 0x39},     {"Key 0", 0x30, 0x29, 0x30},        {"Key -", 0x2D, 0x5F, 0x2D},
    {"Key =", 0x3D, 0x2B, 0x3D},     {"Key Del", 0x7F, 0x08, 0x7F},      {"Key KP7", 0x37, 0x37, 0xA8},
    {"Key KP8", 0x38, 0x38, 0xA7},   {"Key KP9", 0x39, 0x39, 0xA6},      {"Key Break", 0xB9, 0xB9, 0xB9},
    {"Key Home", 0xB7, 0xB8, 0xB7},  {"Key Tab", 0x09, 0x09, 0x09},      {"Key Q", 0x71, 0x51, 0x11},
    {"Key W", 0x77, 0x57, 0x17},     {"Key E", 0x65, 0x45, 0x05},        {"Key R", 0x72, 0x52, 0x12},
    {"Key T", 0x74, 0x54, 0x14},     {"Key Y", 0x79, 0x59, 0x19},        {"Key U", 0x75, 0x55, 0x15},
    {"Key I", 0x69, 0x49, 0x09},     {"Key O", 0x6F, 0x4F, 0x0F},        {"Key P", 0x70, 0x50, 0x10},
    {"Key [", 0x5B, 0x7B, 0x5B},     {"Key ]", 0x5D, 0x7D, 0x1D},        {"Key KP4", 0x34, 0x34, 0xAB},
    {"Key KP5", 0x35, 0x35, 0xAA},   {"Key KP6", 0x36, 0x36, 0xA9},      {"Key A", 0x61, 0x41, 0x01},
    {"Key S", 0x73, 0x53, 0x13},     {"Key D", 0x64, 0x44, 0x04},        {"Key F", 0x66, 0x46, 0x06},
    {"Key G", 0x67, 0x47, 0x07},     {"Key H", 0x68, 0x48, 0x08},        {"Key J", 0x6A, 0x4A, 0x0A},
    {"Key K", 0x6B, 0x4B, 0x0B},     {"Key L", 0x6C, 0x4C, 0x0C},        {"Key ;", 0x3B, 0x3A, 0x3B},
    {"Key '", 0x27, 0x22, 0x27},     {"Key Return", 0x0D, 0x0D, 0x0D},   {"Key KP1", 0x31, 0x31, 0xAE},
    {"Key KP2", 0x32, 0x32, 0xAD},   {"Key KP3", 0x33, 0x33, 0xAC},      {"Key Up", 0xB3, 0xB3, 0xB3},
    {"Key Down", 0xB4, 0xB4, 0xB4},  {"Key Z", 0x7A, 0x5A, 0x1A},        {"Key X", 0x78, 0x58, 0x18},
    {"Key C", 0x63, 0x43, 0x03},     {"Key V", 0x76, 0x56, 0x16},        {"Key B", 0x62, 0x42, 0x02},
    {"Key N", 0x6E, 0x4E, 0x0E},     {"Key M", 0x6D, 0x4D, 0x0D},        {"Key ,", 0x2C, 0x3C, 0x2C},
    {"Key .", 0x2E, 0x3E, 0x2E},     {"Key /", 0x2F, 0x3F, 0x2F},        {"Key KP0", 0x30, 0x30, 0xAF},
    {"Key KP.", 0x2E, 0x2E, 0xB0},   {"Key Left", 0xB5, 0xB5, 0xB5},     {"Key Right", 0xB6, 0xB6, 0xB6},
    {"Key Space", 0x20, 0x20, 0x20}, {"Key New Line", 0x0A, 0x0A, 0xB1}, {"Key KP-", 0x2D, 0x2D, 0xB2},
};
constexpr std::uint8_t kNothing = 0xFF;

} // namespace

// The rows are the order in which the keyboard's matrix is wired, which runs along them; the widths and the function
// keys' places are a guess.
const std::vector<MatrixRow>& Keyboard::rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key F1", "F1", "", "", -1, 0, "F1", 1.0f, kModifier},
        {"Key F2", "F2", "", "", -1, 0, "F2", 1.0f, kModifier},
        {"Key F3", "F3", "", "", -1, 0, "F3", 1.0f, kModifier},
        {"Key F4", "F4", "", "", -1, 0, "F4", 1.0f, kModifier},
        {"Key F5", "F5", "", "", -1, 0, "F5", 1.0f, kModifier},
        {"Key F6", "F6", "", "", -1, 0, "F6", 1.0f, kModifier},
        {"Key F7", "F7", "", "", -1, 0, "F7", 1.0f, kModifier},
        {"Key F8", "F8", "", "", -1, 0, "F8", 1.0f, kModifier},
        {"Key F9", "F9", "", "", -1, 0, "F9", 1.0f, kModifier},
        {"Key F10", "F10", "", "", -1, 0, "F10", 1.0f, kModifier},
        {"Key F11", "F11", "", "", -1, 0, "F11", 1.0f, kModifier},
        {"Key F12", "F12", "", "", -1, 0, "F12", 1.0f, kModifier},
        {"Key F13", "F13", "", "", -1, 0, "Left Alt+3", 1.0f, kModifier},
        {"Key F14", "F14", "", "", -1, 0, "Left Alt+4", 1.0f, kModifier},
        {"Key F15", "F15", "", "", -1, 0, "Left Alt+5", 1.0f, kModifier},
        {"Key F16", "F16", "", "", -1, 0, "Left Alt+6", 1.0f, kModifier},
        {"Key F17", "F17", "", "", -1, 0, "Left Alt+7", 1.0f, kModifier},
        {"Key F18", "F18", "", "", -1, 0, "Left Alt+8", 1.0f, kModifier},
        {"Key F19", "F19", "", "", -1, 0, "Left Alt+9", 1.0f, kModifier}}},
      {{{"Key ~", "~", "PRINT", "", -1, 0, "`"},
        {"Key \\", "\\", "|", "", -1, 0, "\\"},
        {"Key Esc", "ESC", "", "", -1, 0, "Escape", 1.0f, kModifier},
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
        {"Key Del", "DEL", "BS", "", -1, 0, "Backspace", 1.0f, kModifier},
        {"Key KP7", "7", "", "", -1, 0, "Keypad 7"},
        {"Key KP8", "8", "", "", -1, 0, "Keypad 8"},
        {"Key KP9", "9", "", "", -1, 0, "Keypad 9"}}},
      {{{"Key Break", "BREAK", "", "", -1, 0, "Pause", 1.0f, kModifier},
        {"Key Home", "HOME", "", "", -1, 0, "Home", 1.0f, kModifier},
        {"Key Tab", "TAB", "", "", -1, 0, "Tab", 1.5f, kModifier},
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
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key KP4", "4", "", "", -1, 0, "Keypad 4"},
        {"Key KP5", "5", "", "", -1, 0, "Keypad 5"},
        {"Key KP6", "6", "", "", -1, 0, "Keypad 6"}}},
      {{{"Key Shift Lock", "SHIFT LOCK", "", "", -1, 0, "Insert", 1.0f, kModifier},
        {"Key Ctrl", "CTRL", "", "", -1, 0, "Left Ctrl, Right Ctrl", 1.0f, kShift},
        {"Key Caps Lock", "CAPS LOCK", "", "", -1, 0, "CapsLock", 1.0f, kModifier},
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
        {"Key Return", "RETURN", "", "", -1, 0, "Return", 2.0f, kModifier},
        {"Key KP1", "1", "", "", -1, 0, "Keypad 1"},
        {"Key KP2", "2", "", "", -1, 0, "Keypad 2"},
        {"Key KP3", "3", "", "", -1, 0, "Keypad 3"}}},
      {{{"Key Up", "↑", "", "", -1, 0, "Up", 1.0f, kModifier},
        {"Key Down", "↓", "", "", -1, 0, "Down", 1.0f, kModifier},
        {"Key Shift", "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 2.0f, kShift},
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
        {"Key Shift", "SHIFT", "", "", -1, 0, "", 2.0f, kShift},
        {"Key KP0", "0", "", "", -1, 0, "Keypad 0", 2.0f},
        {"Key KP.", ".", "", "", -1, 0, "Keypad ."}}},
      {{{"Key Left", "←", "", "", -1, 0, "Left", 1.0f, kModifier},
        {"Key Right", "→", "", "", -1, 0, "Right", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 2.5f},
        {"Key Space", " ", "", "", -1, 0, "Space", 8.0f},
        {"", "", "", "", -1, 0, "", 2.5f},
        {"Key New Line", "NEW LINE", "", "", -1, 0, "Keypad Enter", 2.0f, kModifier},
        {"Key KP-", "-", "", "", -1, 0, "Keypad -"}}}};
  return kRows;
}

Keyboard::Keyboard(emu::ControllerDefinition& controller, std::int64_t cpu_hz)
    : keys_(controller, rows()), cpu_hz_(cpu_hz), shift_(keys_.key_index("Key Shift")),
      control_(keys_.key_index("Key Ctrl")), caps_lock_(keys_.key_index("Key Caps Lock")),
      shift_lock_(keys_.key_index("Key Shift Lock")) {
  for (const auto& code : kCodes) {
    indexes_.push_back(keys_.key_index(code.control));
  }
  held_.assign(indexes_.size(), 0);
}

void Keyboard::reset() {
  std::ranges::fill(held_, std::uint8_t{0});
  queue_.fill(0);
  waiting_ = 0;
  caps_ = shifted_ = caps_held_ = shift_held_ = false;
  repeating_ = -1;
  repeat_at_ = free_at_ = 0;
}

void Keyboard::sample(const emu::InputFrame& input, std::int64_t now) {
  constexpr std::int64_t kDelayPercent = 75; // of a second, and then 15 a second
  constexpr std::int64_t kRepeatRate = 15;
  keys_.sample(input);
  const bool caps = keys_.pressed(caps_lock_);
  const bool lock = keys_.pressed(shift_lock_);
  caps_ = caps_ != (caps && !caps_held_);
  shifted_ = shifted_ != (lock && !shift_held_);
  caps_held_ = caps;
  shift_held_ = lock;
  for (std::size_t key = 0; key < indexes_.size(); ++key) {
    const bool down = keys_.pressed(indexes_[key]);
    if (down && held_[key] == 0) {
      send(key);
      repeating_ = static_cast<std::int32_t>(key);
      repeat_at_ = now + cpu_hz_ * kDelayPercent / 100;
    } else if (!down && repeating_ == static_cast<std::int32_t>(key)) {
      repeating_ = -1;
    }
    held_[key] = down ? 1 : 0;
  }
  if (repeating_ >= 0 && now >= repeat_at_) {
    send(static_cast<std::size_t>(repeating_));
    repeat_at_ += cpu_hz_ / kRepeatRate;
  }
}

void Keyboard::send(std::size_t key) {
  const auto& codes = kCodes[key];
  const bool letter = codes.plain >= 'a' && codes.plain <= 'z';
  std::uint8_t code = codes.plain;
  if (keys_.pressed(control_)) {
    code = codes.with_control;
  } else if (keys_.pressed(shift_) || shifted_ || (caps_ && letter)) {
    code = codes.shifted;
  }
  if (code != kNothing && waiting_ < static_cast<std::int32_t>(queue_.size())) {
    queue_[static_cast<std::size_t>(waiting_++)] = code;
  }
}

std::optional<std::uint8_t> Keyboard::take(std::int64_t now) {
  constexpr std::int64_t kBits = 11; // a start bit, eight, and two stop bits, at 1200 baud
  constexpr std::int64_t kBaud = 1200;
  if (waiting_ == 0 || now < free_at_) {
    return std::nullopt;
  }
  const auto code = queue_[0];
  std::ranges::rotate(queue_, queue_.begin() + 1);
  --waiting_;
  free_at_ = now + cpu_hz_ * kBits / kBaud;
  return code;
}

std::vector<std::string> Keyboard::lit() const {
  std::vector<std::string> lit;
  if (caps_) {
    lit.emplace_back("Key Caps Lock");
  }
  if (shifted_) {
    lit.emplace_back("Key Shift Lock");
  }
  return lit;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync_array("queue", std::span(queue_));
    archive.sync("waiting", waiting_);
    archive.sync("caps", caps_);
    archive.sync("shift_lock", shifted_);
    archive.sync("caps_held", caps_held_);
    archive.sync("shift_held", shift_held_);
    archive.sync("repeating", repeating_);
    archive.sync("repeat_at", repeat_at_);
    archive.sync("free_at", free_at_);
  });
}

} // namespace vitrine::cores::zorba

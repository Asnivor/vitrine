// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/idpartner/keyboard.h"

#include <algorithm>
#include <span>
#include <string_view>

namespace vitrine::cores::idpartner {

namespace {

constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

struct Codes {
  std::string_view control;
  std::uint8_t plain;
  std::uint8_t shifted;
  std::uint8_t with_control;
};
// What the keys send, from the table in the user's manual. SET UP's and SCH's are from the system's
// interrupt routine, which opens its settings for the one and holds its output for the other.
constexpr Codes kCodes[] = {
    {"Key Set Up", 0xFE, 0xFE, 0xFE},   {"Key Up", 0x0B, 0x0B, 0x0B},    {"Key Down", 0x0A, 0x0A, 0x0A},
    {"Key Left", 0x08, 0x08, 0x08},     {"Key Right", 0x0C, 0x0C, 0x0C}, {"Key PF1", 0x04, 0x04, 0x04},
    {"Key PF2", 0x05, 0x05, 0x05},      {"Key PF3", 0x06, 0x06, 0x06},   {"Key PF4", 0x07, 0x07, 0x07},
    {"Key Esc", 0x1B, 0x1B, 0x1B},      {"Key 1", 0x31, 0x21, 0x31},     {"Key 2", 0x32, 0x22, 0x32},
    {"Key 3", 0x33, 0x23, 0x33},        {"Key 4", 0x34, 0x24, 0x34},     {"Key 5", 0x35, 0x25, 0x35},
    {"Key 6", 0x36, 0x27, 0x36},        {"Key 7", 0x37, 0x26, 0x37},     {"Key 8", 0x38, 0x2A, 0x38},
    {"Key 9", 0x39, 0x28, 0x39},        {"Key 0", 0x30, 0x29, 0x30},     {"Key -", 0x2D, 0x5F, 0x2D},
    {"Key =", 0x3D, 0x2B, 0x3D},        {"Key /", 0x2F, 0x3F, 0x2F},     {"Key Backspace", 0x08, 0x08, 0x08},
    {"Key Break", 0x00, 0x00, 0x00},    {"Key KP7", 0x37, 0x37, 0x37},   {"Key KP8", 0x38, 0x38, 0x38},
    {"Key KP9", 0x39, 0x39, 0x39},      {"Key KP-", 0x2D, 0x2D, 0x2D},   {"Key KP4", 0x34, 0x34, 0x34},
    {"Key KP5", 0x35, 0x35, 0x35},      {"Key KP6", 0x36, 0x36, 0x36},   {"Key KP,", 0x2C, 0x2C, 0x2C},
    {"Key KP1", 0x31, 0x31, 0x31},      {"Key KP2", 0x32, 0x32, 0x32},   {"Key KP3", 0x33, 0x33, 0x33},
    {"Key KP Enter", 0x0D, 0x0D, 0x0D}, {"Key KP0", 0x30, 0x30, 0x30},   {"Key KP.", 0x2E, 0x2E, 0x2E},
    {"Key Tab", 0x09, 0x09, 0x09},      {"Key Q", 0x71, 0x51, 0x11},     {"Key W", 0x77, 0x57, 0x17},
    {"Key E", 0x65, 0x45, 0x05},        {"Key R", 0x72, 0x52, 0x12},     {"Key T", 0x74, 0x54, 0x14},
    {"Key Z", 0x7A, 0x5A, 0x1A},        {"Key U", 0x75, 0x55, 0x15},     {"Key I", 0x69, 0x49, 0x09},
    {"Key O", 0x6F, 0x4F, 0x0F},        {"Key P", 0x70, 0x50, 0x10},     {"Key A", 0x61, 0x41, 0x01},
    {"Key S", 0x73, 0x53, 0x13},        {"Key D", 0x64, 0x44, 0x04},     {"Key F", 0x66, 0x46, 0x06},
    {"Key G", 0x67, 0x47, 0x07},        {"Key H", 0x68, 0x48, 0x08},     {"Key J", 0x6A, 0x4A, 0x0A},
    {"Key K", 0x6B, 0x4B, 0x0B},        {"Key L", 0x6C, 0x4C, 0x0C},     {"Key Y", 0x79, 0x59, 0x19},
    {"Key X", 0x78, 0x58, 0x18},        {"Key C", 0x63, 0x43, 0x03},     {"Key V", 0x76, 0x56, 0x16},
    {"Key B", 0x62, 0x42, 0x02},        {"Key N", 0x6E, 0x4E, 0x0E},     {"Key M", 0x6D, 0x4D, 0x0D},
    {"Key Š", 0x7B, 0x5B, 0x1B},        {"Key Đ", 0x7C, 0x5C, 0x1C},     {"Key Č", 0x7E, 0x5E, 0x1E},
    {"Key Ć", 0x7D, 0x5D, 0x1D},        {"Key Ž", 0x60, 0x40, 0x00},     {"Key Delete", 0x7F, 0x7F, 0x7F},
    {"Key Return", 0x0D, 0x0D, 0x0D},   {"Key <", 0x3C, 0x3E, 0x3C},     {"Key Scroll", 0xB0, 0xB0, 0xB0},
    {"Key ,", 0x2C, 0x3B, 0x2C},        {"Key .", 0x2E, 0x3A, 0x2E},     {"Key Line Feed", 0x0A, 0x0A, 0x0A},
    {"Key Space", 0x20, 0x20, 0x20},
};

} // namespace

// The keys' places are from photographs. The host's keys go by position where the keyboard is Slovenian.
const std::vector<MatrixRow>& Keyboard::rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"", "", "", "", -1, 0, "", 1.00f},
        {"Key Set Up", "SET UP", "", "", -1, 0, "F5", 2.00f, kModifier},
        {"", "", "", "", -1, 0, "", 8.50f},
        {"Key Up", "↑", "", "", -1, 0, "Up", 1.00f, kModifier},
        {"Key Down", "↓", "", "", -1, 0, "Down", 1.00f, kModifier},
        {"Key Left", "←", "", "", -1, 0, "Left", 1.00f, kModifier},
        {"Key Right", "→", "", "", -1, 0, "Right", 1.00f, kModifier},
        {"", "", "", "", -1, 0, "", 1.50f},
        {"Key PF1", "PF1", "", "", -1, 0, "F1", 1.00f, kModifier},
        {"Key PF2", "PF2", "", "", -1, 0, "F2", 1.00f, kModifier},
        {"Key PF3", "PF3", "", "", -1, 0, "F3", 1.00f, kModifier},
        {"Key PF4", "PF4", "", "", -1, 0, "F4", 1.00f, kModifier}}},
      {{{"", "", "", "", -1, 0, "", 1.00f},
        {"Key Esc", "ESC", "", "", -1, 0, "Escape", 1.00f, kModifier},
        {"Key 1", "1", "!", "", -1, 0, "1"},
        {"Key 2", "2", "\"", "", -1, 0, "2"},
        {"Key 3", "3", "#", "", -1, 0, "3"},
        {"Key 4", "4", "$", "", -1, 0, "4"},
        {"Key 5", "5", "%", "", -1, 0, "5"},
        {"Key 6", "6", "'", "", -1, 0, "6"},
        {"Key 7", "7", "&", "", -1, 0, "7"},
        {"Key 8", "8", "*", "", -1, 0, "8"},
        {"Key 9", "9", "(", "", -1, 0, "9"},
        {"Key 0", "0", ")", "", -1, 0, "0"},
        {"Key -", "-", "_", "", -1, 0, "-"},
        {"Key =", "=", "+", "", -1, 0, "="},
        {"Key /", "/", "?", "", -1, 0, "\\"},
        {"Key Backspace", "BS", "", "", -1, 0, "Backspace", 1.00f, kModifier},
        {"Key Break", "BRK", "", "", -1, 0, "Pause", 1.00f, kModifier},
        {"", "", "", "", -1, 0, "", 0.50f},
        {"Key KP7", "7", "", "", -1, 0, "Keypad 7"},
        {"Key KP8", "8", "", "", -1, 0, "Keypad 8"},
        {"Key KP9", "9", "", "", -1, 0, "Keypad 9"},
        {"Key KP-", "-", "", "", -1, 0, "Keypad -"}}},
      {{{"", "", "", "", -1, 0, "", 1.00f},
        {"Key Tab", "TAB", "", "", -1, 0, "Tab", 1.50f, kModifier},
        {"Key Q", "Q", "", "", -1, 0, "Q"},
        {"Key W", "W", "", "", -1, 0, "W"},
        {"Key E", "E", "", "", -1, 0, "E"},
        {"Key R", "R", "", "", -1, 0, "R"},
        {"Key T", "T", "", "", -1, 0, "T"},
        {"Key Z", "Z", "", "", -1, 0, "Y"},
        {"Key U", "U", "", "", -1, 0, "U"},
        {"Key I", "I", "", "", -1, 0, "I"},
        {"Key O", "O", "", "", -1, 0, "O"},
        {"Key P", "P", "", "", -1, 0, "P"},
        {"Key Š", "Š", "", "", -1, 0, "["},
        {"Key Đ", "Đ", "", "", -1, 0, "]"},
        {"Key Delete", "DEL", "", "", -1, 0, "Delete", 1.50f, kModifier},
        {"", "", "", "", -1, 0, "", 1.00f},
        {"Key KP4", "4", "", "", -1, 0, "Keypad 4"},
        {"Key KP5", "5", "", "", -1, 0, "Keypad 5"},
        {"Key KP6", "6", "", "", -1, 0, "Keypad 6"},
        {"Key KP,", ",", "", "", -1, 0, "Keypad +"}}},
      {{{"Key Ctrl", "CTL", "", "", -1, 0, "Left Ctrl, Right Ctrl", 1.00f, kShift},
        {"Key Caps", "CAPS", "", "", -1, 0, "CapsLock", 1.50f, kModifier},
        {"Key A", "A", "", "", -1, 0, "A"},
        {"Key S", "S", "", "", -1, 0, "S"},
        {"Key D", "D", "", "", -1, 0, "D"},
        {"Key F", "F", "", "", -1, 0, "F"},
        {"Key G", "G", "", "", -1, 0, "G"},
        {"Key H", "H", "", "", -1, 0, "H"},
        {"Key J", "J", "", "", -1, 0, "J"},
        {"Key K", "K", "", "", -1, 0, "K"},
        {"Key L", "L", "", "", -1, 0, "L"},
        {"Key Č", "Č", "", "", -1, 0, ";"},
        {"Key Ć", "Ć", "", "", -1, 0, "'"},
        {"Key Return", "RET", "", "", -1, 0, "Return", 2.00f, kModifier},
        {"Key <", "<", ">", "", -1, 0, "`"},
        {"", "", "", "", -1, 0, "", 0.50f},
        {"Key KP1", "1", "", "", -1, 0, "Keypad 1"},
        {"Key KP2", "2", "", "", -1, 0, "Keypad 2"},
        {"Key KP3", "3", "", "", -1, 0, "Keypad 3"},
        {"Key KP Enter", "ENT", "", "", -1, 0, "Keypad Enter", 1.00f, kModifier}}},
      {{{"Key Scroll", "SCH", "", "", -1, 0, "ScrollLock", 1.00f, kModifier},
        {"Key Shift", "SHIFT", "", "", -1, 0, "Left Shift, Right Shift", 2.00f, kShift},
        {"Key Y", "Y", "", "", -1, 0, "Z"},
        {"Key X", "X", "", "", -1, 0, "X"},
        {"Key C", "C", "", "", -1, 0, "C"},
        {"Key V", "V", "", "", -1, 0, "V"},
        {"Key B", "B", "", "", -1, 0, "B"},
        {"Key N", "N", "", "", -1, 0, "N"},
        {"Key M", "M", "", "", -1, 0, "M"},
        {"Key ,", ",", ";", "", -1, 0, ","},
        {"Key .", ".", ":", "", -1, 0, "."},
        {"Key Ž", "Ž", "", "", -1, 0, "/"},
        {"Key Shift", "SHIFT", "", "", -1, 0, "", 1.50f, kShift},
        {"Key Line Feed", "LF", "", "", -1, 0, "F6", 1.00f, kModifier},
        {"", "", "", "", -1, 0, "", 1.00f},
        {"Key KP0", "0", "", "", -1, 0, "Keypad 0", 2.00f},
        {"Key KP.", ".", "", "", -1, 0, "Keypad ."}}},
      {{{"", "", "", "", -1, 0, "", 3.50f}, {"Key Space", " ", "", "", -1, 0, "Space", 8.00f}}}};
  return kRows;
}

Keyboard::Keyboard(emu::ControllerDefinition& controller, std::int64_t cpu_hz)
    : keys_(controller, rows()), cpu_hz_(cpu_hz), shift_(keys_.key_index("Key Shift")),
      control_(keys_.key_index("Key Ctrl")), caps_lock_(keys_.key_index("Key Caps")) {
  for (const auto& code : kCodes) {
    indexes_.push_back(keys_.key_index(code.control));
  }
  held_.assign(indexes_.size(), 0);
}

void Keyboard::reset() {
  std::ranges::fill(held_, std::uint8_t{0});
  queue_.fill(0);
  waiting_ = 0;
  caps_ = caps_held_ = false;
  clicks_ = repeats_ = qwertz_ = true;
  repeating_ = -1;
  repeat_at_ = free_at_ = beeps_until_ = 0;
}

void Keyboard::sample(const emu::InputFrame& input, std::int64_t now) {
  constexpr std::int64_t kDelayPercent = 50; // of a second, and then 15 a second: a guess
  constexpr std::int64_t kRepeatRate = 15;
  keys_.sample(input);
  const bool caps = keys_.pressed(caps_lock_);
  caps_ = caps_ != (caps && !caps_held_);
  caps_held_ = caps;
  for (std::size_t key = 0; key < indexes_.size(); ++key) {
    const bool down = keys_.pressed(indexes_[key]);
    if (down && held_[key] == 0) {
      send(key, now);
      repeating_ = static_cast<std::int32_t>(key);
      repeat_at_ = now + cpu_hz_ * kDelayPercent / 100;
    } else if (!down && repeating_ == static_cast<std::int32_t>(key)) {
      repeating_ = -1;
    }
    held_[key] = down ? 1 : 0;
  }
  if (repeats_ && repeating_ >= 0 && now >= repeat_at_) {
    send(static_cast<std::size_t>(repeating_), now);
    repeat_at_ += cpu_hz_ / kRepeatRate;
  }
}

void Keyboard::send(std::size_t key, std::int64_t now) {
  constexpr std::int64_t kClicksPerSecond = 250; // how short a click is
  const auto& codes = kCodes[key];
  std::uint8_t code = codes.plain;
  if (keys_.pressed(control_)) {
    code = codes.with_control;
  } else if (keys_.pressed(shift_) || (caps_ && codes.control.size() == 5 && code >= 'a' && code <= 'z')) {
    code = codes.shifted;
  }
  if (const int letter = code | 0x60; !qwertz_ && codes.control.size() == 5 && (letter == 'y' || letter == 'z')) {
    code ^= 'y' ^ 'z';
  }
  if (clicks_) {
    beeps_until_ = std::max(beeps_until_, now + cpu_hz_ / kClicksPerSecond);
  }
  if (waiting_ < static_cast<std::int32_t>(queue_.size())) {
    queue_[static_cast<std::size_t>(waiting_++)] = code;
  }
}

std::optional<std::uint8_t> Keyboard::take(std::int64_t now) {
  constexpr std::int64_t kBits = 10;
  constexpr std::int64_t kBaud = 300;
  if (waiting_ == 0 || now < free_at_) {
    return std::nullopt;
  }
  const auto code = queue_[0];
  std::ranges::rotate(queue_, queue_.begin() + 1);
  --waiting_;
  free_at_ = now + cpu_hz_ * kBits / kBaud;
  return code;
}

void Keyboard::receive(std::uint8_t code, std::int64_t now) {
  constexpr std::uint8_t kSetUp = 0x57; // a code with these bits holds the keyboard's settings in its others
  if ((code & kSetUp) == kSetUp) {
    clicks_ = (code & 0x08) == 0;
    repeats_ = (code & 0x20) == 0;
    qwertz_ = (code & 0x80) != 0;
    return;
  }
  if ((code & 3) == 2) {
    beeps_until_ = now + cpu_hz_ / 10;
  } else if ((code & 7) == 4) {
    beeps_until_ = now + cpu_hz_ / 2;
  }
}

std::vector<std::string> Keyboard::lit() const {
  return caps_ ? std::vector<std::string>{"Key Caps"} : std::vector<std::string>{};
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("held", std::span(held_));
    archive.sync_array("queue", std::span(queue_));
    archive.sync("waiting", waiting_);
    archive.sync("caps", caps_);
    archive.sync("caps_held", caps_held_);
    archive.sync("clicks", clicks_);
    archive.sync("repeats", repeats_);
    archive.sync("qwertz", qwertz_);
    archive.sync("repeating", repeating_);
    archive.sync("repeat_at", repeat_at_);
    archive.sync("free_at", free_at_);
    archive.sync("beeps_until", beeps_until_);
  });
}

} // namespace vitrine::cores::idpartner

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/riscpc/keyboard.h"

#include <algorithm>
#include <span>
#include <string_view>

namespace vitrine::cores::riscpc {
namespace {

struct Key {
  std::string_view name;  // after "Key "; empty: a gap
  std::string_view label; // empty: the name
  std::string_view shifted;
  std::uint16_t code; // scan code set 2, with E000 for the extended ones
  float width;
};

constexpr std::uint16_t kPrint = devices::AtKeyboard::kPrintScreen;
constexpr std::uint16_t kPause = devices::AtKeyboard::kPause;

constexpr Key gap(float width) { return {"", "", "", 0, width}; }

// The keyboard that came with the machine: 102 keys, in the United Kingdom's arrangement.
constexpr Key kRow0[] = {{"Escape", "Esc", "", 0x76, 1},   gap(1),
                         {"F1", "", "", 0x05, 1},          {"F2", "", "", 0x06, 1},
                         {"F3", "", "", 0x04, 1},          {"F4", "", "", 0x0C, 1},
                         gap(0.5f),                        {"F5", "", "", 0x03, 1},
                         {"F6", "", "", 0x0B, 1},          {"F7", "", "", 0x83, 1},
                         {"F8", "", "", 0x0A, 1},          gap(0.5f),
                         {"F9", "", "", 0x01, 1},          {"F10", "", "", 0x09, 1},
                         {"F11", "", "", 0x78, 1},         {"F12", "", "", 0x07, 1},
                         gap(0.5f),                        {"Print", "", "", kPrint, 1},
                         {"Scroll Lock", "Scroll", "", 0x7E, 1}, {"Break", "", "", kPause, 1}};
constexpr Key kRow1[] = {{"`", "", "\xC2\xAC", 0x0E, 1},
                         {"1", "", "!", 0x16, 1},
                         {"2", "", "\"", 0x1E, 1},
                         {"3", "", "\xC2\xA3", 0x26, 1},
                         {"4", "", "$", 0x25, 1},
                         {"5", "", "%", 0x2E, 1},
                         {"6", "", "^", 0x36, 1},
                         {"7", "", "&", 0x3D, 1},
                         {"8", "", "*", 0x3E, 1},
                         {"9", "", "(", 0x46, 1},
                         {"0", "", ")", 0x45, 1},
                         {"-", "", "_", 0x4E, 1},
                         {"=", "", "+", 0x55, 1},
                         {"Backspace", "\xE2\x86\x90", "", 0x66, 2},
                         gap(0.5f),
                         {"Insert", "", "", 0xE070, 1},
                         {"Home", "", "", 0xE06C, 1},
                         {"Page Up", "PgUp", "", 0xE07D, 1},
                         gap(0.5f),
                         {"Num Lock", "Num", "", 0x77, 1},
                         {"KP /", "/", "", 0xE04A, 1},
                         {"KP *", "*", "", 0x7C, 1},
                         {"KP -", "-", "", 0x7B, 1}};
constexpr Key kRow2[] = {{"Tab", "", "", 0x0D, 1.5f},
                         {"Q", "", "", 0x15, 1},
                         {"W", "", "", 0x1D, 1},
                         {"E", "", "", 0x24, 1},
                         {"R", "", "", 0x2D, 1},
                         {"T", "", "", 0x2C, 1},
                         {"Y", "", "", 0x35, 1},
                         {"U", "", "", 0x3C, 1},
                         {"I", "", "", 0x43, 1},
                         {"O", "", "", 0x44, 1},
                         {"P", "", "", 0x4D, 1},
                         {"[", "", "{", 0x54, 1},
                         {"]", "", "}", 0x5B, 1},
                         gap(0.25f),
                         {"Return", "\xE2\x86\xB5", "", 0x5A, 1.25f},
                         gap(0.5f),
                         {"Delete", "Del", "", 0xE071, 1},
                         {"Copy", "End", "", 0xE069, 1},
                         {"Page Down", "PgDn", "", 0xE07A, 1},
                         gap(0.5f),
                         {"KP 7", "7", "", 0x6C, 1},
                         {"KP 8", "8", "", 0x75, 1},
                         {"KP 9", "9", "", 0x7D, 1},
                         {"KP +", "+", "", 0x79, 1}};
constexpr Key kRow3[] = {{"Caps Lock", "Caps", "", 0x58, 1.75f},
                         {"A", "", "", 0x1C, 1},
                         {"S", "", "", 0x1B, 1},
                         {"D", "", "", 0x23, 1},
                         {"F", "", "", 0x2B, 1},
                         {"G", "", "", 0x34, 1},
                         {"H", "", "", 0x33, 1},
                         {"J", "", "", 0x3B, 1},
                         {"K", "", "", 0x42, 1},
                         {"L", "", "", 0x4B, 1},
                         {";", "", ":", 0x4C, 1},
                         {"'", "", "@", 0x52, 1},
                         {"#", "", "~", 0x5D, 1},
                         gap(5.75f - 0.5f),
                         {"KP 4", "4", "", 0x6B, 1},
                         {"KP 5", "5", "", 0x73, 1},
                         {"KP 6", "6", "", 0x74, 1}};
constexpr Key kRow4[] = {{"Left Shift", "Shift", "", 0x12, 1.25f},
                         {"\\", "", "|", 0x61, 1},
                         {"Z", "", "", 0x1A, 1},
                         {"X", "", "", 0x22, 1},
                         {"C", "", "", 0x21, 1},
                         {"V", "", "", 0x2A, 1},
                         {"B", "", "", 0x32, 1},
                         {"N", "", "", 0x31, 1},
                         {"M", "", "", 0x3A, 1},
                         {",", "", "<", 0x41, 1},
                         {".", "", ">", 0x49, 1},
                         {"/", "", "?", 0x4A, 1},
                         {"Right Shift", "Shift", "", 0x59, 2.75f},
                         gap(1.5f),
                         {"Up", "\xE2\x86\x91", "", 0xE075, 1},
                         gap(1.5f),
                         {"KP 1", "1", "", 0x69, 1},
                         {"KP 2", "2", "", 0x72, 1},
                         {"KP 3", "3", "", 0x7A, 1},
                         {"KP Enter", "Enter", "", 0xE05A, 1}};
constexpr Key kRow5[] = {{"Left Ctrl", "Ctrl", "", 0x14, 1.5f},
                         gap(1),
                         {"Left Alt", "Alt", "", 0x11, 1.5f},
                         {"Space", " ", "", 0x29, 7},
                         {"Right Alt", "Alt", "", 0xE011, 1.5f},
                         gap(1),
                         {"Right Ctrl", "Ctrl", "", 0xE014, 1.5f},
                         gap(0.5f),
                         {"Left", "\xE2\x86\x90", "", 0xE06B, 1},
                         {"Down", "\xE2\x86\x93", "", 0xE072, 1},
                         {"Right", "\xE2\x86\x92", "", 0xE074, 1},
                         gap(0.5f),
                         {"KP 0", "0", "", 0x70, 2},
                         {"KP .", ".", "", 0x71, 1}};

constexpr std::uint16_t kDelete = 0xE071;
constexpr std::array<std::span<const Key>, 6> kRows = {kRow0, kRow1, kRow2, kRow3, kRow4, kRow5};

std::string control(const Key& key) { return "Key " + std::string(key.name); }

bool is_modifier(const Key& key) { return key.name.starts_with("Left ") || key.name.starts_with("Right "); }

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) {
  std::size_t index = 0;
  for (const auto& row : kRows) {
    for (const Key& key : row) {
      if (!key.name.empty()) {
        controls_.at(index) = controller.add_button(control(key), "Keyboard");
        ++index;
      }
    }
  }
  constexpr std::array<const char*, 3> kButtons = {"Mouse Left", "Mouse Middle", "Mouse Right"};
  for (std::size_t i = 0; i < kButtons.size(); ++i) {
    mouse_controls_[i] = controller.add_button(kButtons[i], "Mouse");
  }
  horizontal_ = controller.add_axis("Mouse X", {-64, 63, 0}, "Mouse");
  vertical_ = controller.add_axis("Mouse Y", {-64, 63, 0}, "Mouse");
}

void Keyboard::update(const emu::InputFrame& input) {
  // A key held through the keyboard's self-test is sent when that ends: how RISC OS sees the Delete, or R or T, that is
  // held while the machine is switched on. Until then every key is let go, which a testing keyboard doesn't report.
  std::size_t index = 0;
  for (const auto& row : kRows) {
    for (const Key& key : row) {
      if (key.name.empty()) {
        continue;
      }
      const bool down = !keyboard_.self_testing() &&
                        (input.pressed(controls_[index]) || (delete_held_ && key.code == kDelete));
      if (down != down_[index]) {
        down_[index] = down;
        keyboard_.key(key.code, down);
      }
      ++index;
    }
  }
  mouse_buttons_ = static_cast<std::uint8_t>((input.pressed(mouse_controls_[0]) ? devices::Ps2Mouse::kLeft : 0) |
                                             (input.pressed(mouse_controls_[1]) ? devices::Ps2Mouse::kMiddle : 0) |
                                             (input.pressed(mouse_controls_[2]) ? devices::Ps2Mouse::kRight : 0));
  x_ += input.axis(horizontal_);
  y_ -= input.axis(vertical_);
}

Keyboard::Movement Keyboard::take_movement(int most) {
  const Movement movement{std::clamp(x_, -most, most), std::clamp(y_, -most, most)};
  x_ -= movement.x;
  y_ -= movement.y;
  return movement;
}

std::vector<emu::KeyboardRow> Keyboard::keyboard_layout() const {
  std::vector<emu::KeyboardRow> rows;
  for (const auto& row : kRows) {
    auto& keys = rows.emplace_back().keys;
    for (const Key& key : row) {
      if (key.name.empty()) {
        keys.push_back({"", "", "", key.width});
        continue;
      }
      emu::KeyCap cap;
      cap.control = control(key);
      cap.label = std::string(key.label.empty() ? key.name : key.label);
      cap.alt = std::string(key.shifted);
      cap.width = key.width;
      cap.sticky = is_modifier(key);
      cap.modifier = is_modifier(key) || (key.name.size() > 1 && key.name != "Space" && !key.name.starts_with("KP "));
      keys.push_back(std::move(cap));
    }
  }
  return rows;
}

std::vector<std::string> Keyboard::lit_keys() const {
  std::vector<std::string> result;
  constexpr std::array<const char*, 3> kLamps = {"Key Scroll Lock", "Key Num Lock", "Key Caps Lock"};
  for (std::size_t i = 0; i < kLamps.size(); ++i) {
    if ((keyboard_.leds() >> i & 1) != 0) {
      result.emplace_back(kLamps[i]);
    }
  }
  return result;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> result;
  for (const auto& row : kRows) {
    for (const Key& key : row) {
      if (!key.name.empty()) {
        result[control(key)] = key.name.starts_with("KP ") ? "Keypad " + std::string(key.name.substr(3))
                                                           : std::string(key.name);
      }
    }
  }
  result["Key KP +"] = "Keypad Plus";
  result["Key Copy"] = "End";
  result["Key Print"] = "PrintScreen";
  result["Key Break"] = "Pause";
  result["Key Num Lock"] = "Numlock";
  result["Key Scroll Lock"] = "ScrollLock";
  result["Key Caps Lock"] = "CapsLock";
  result["Key Page Up"] = "PageUp";
  result["Key Page Down"] = "PageDown";
  for (const auto* name : {"Mouse Left", "Mouse Middle", "Mouse Right"}) {
    result[name] = name;
  }
  return result;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("Keyboard", 1, [&] {
    archive.sync_array("Down", std::span(down_));
    keyboard_.sync_state(archive);
    archive.sync("X", x_);
    archive.sync("Y", y_);
    archive.sync("MouseButtons", mouse_buttons_);
    archive.sync("DeleteHeld", delete_held_);
  });
}

} // namespace vitrine::cores::riscpc

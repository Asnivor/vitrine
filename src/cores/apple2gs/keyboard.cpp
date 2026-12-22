// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple2gs/keyboard.h"

#include "devices/io/adb_gs/adb_gs_device.h"

namespace vitrine::cores::apple2gs {

namespace {

constexpr std::uint8_t kResetCode = devices::AdbGsKeyboard::kResetKey;

// By rows, each from left to right with its part of the keypad at the end. The codes are the matrix's (MAME
// a9m0330.cpp); the legends and widths come from photographs of the keyboard.
constexpr Key kTopRow[] = {{"Reset", kResetCode, "reset", "", "", 1.8f}};

constexpr Key kNumberRow[] = {
    {"Esc", 0x35, "esc", "", "Escape"}, {"1", 0x12, "1", "!", "1"},
    {"2", 0x13, "2", "@", "2"},         {"3", 0x14, "3", "#", "3"},
    {"4", 0x15, "4", "$", "4"},         {"5", 0x17, "5", "%", "5"},
    {"6", 0x16, "6", "^", "6"},         {"7", 0x1A, "7", "&", "7"},
    {"8", 0x1C, "8", "*", "8"},         {"9", 0x19, "9", "(", "9"},
    {"0", 0x1D, "0", ")", "0"},         {"Minus", 0x1B, "-", "_", "-"},
    {"Equals", 0x18, "=", "+", "="},    {"Delete", 0x33, "delete", "", "Backspace, Delete", 1.5f},
};
constexpr Key kNumberPad[] = {
    {"Keypad Clear", 0x47, "clear", "", "Numlock"},
    {"Keypad Equals", 0x51, "=", "", "Keypad ="},
    {"Keypad Slash", 0x4B, "/", "", "Keypad /"},
    {"Keypad Asterisk", 0x43, "*", "", "Keypad *"},
};

constexpr Key kUpperRow[] = {
    {"Tab", 0x30, "tab", "", "Tab", 1.5f},
    {"Q", 0x0C, "Q", "", "Q"},
    {"W", 0x0D, "W", "", "W"},
    {"E", 0x0E, "E", "", "E"},
    {"R", 0x0F, "R", "", "R"},
    {"T", 0x11, "T", "", "T"},
    {"Y", 0x10, "Y", "", "Y"},
    {"U", 0x20, "U", "", "U"},
    {"I", 0x22, "I", "", "I"},
    {"O", 0x1F, "O", "", "O"},
    {"P", 0x23, "P", "", "P"},
    {"Left Bracket", 0x21, "[", "{", "["},
    {"Right Bracket", 0x1E, "]", "}", "]"},
};
constexpr Key kUpperPad[] = {
    {"Keypad 7", 0x59, "7", "", "Keypad 7"},
    {"Keypad 8", 0x5B, "8", "", "Keypad 8"},
    {"Keypad 9", 0x5C, "9", "", "Keypad 9"},
    {"Keypad Plus", 0x45, "+", "", "Keypad Plus"},
};

constexpr Key kHomeRow[] = {
    {"Control", kControlCode, "control", "", "Left Ctrl, Right Ctrl", 1.8f},
    {"A", 0x00, "A", "", "A"},
    {"S", 0x01, "S", "", "S"},
    {"D", 0x02, "D", "", "D"},
    {"F", 0x03, "F", "", "F"},
    {"G", 0x05, "G", "", "G"},
    {"H", 0x04, "H", "", "H"},
    {"J", 0x26, "J", "", "J"},
    {"K", 0x28, "K", "", "K"},
    {"L", 0x25, "L", "", "L"},
    {"Semicolon", 0x29, ";", ":", ";"},
    {"Quote", 0x27, "'", "\"", "'"},
    {"Return", 0x24, "return", "", "Return", 1.7f},
};
constexpr Key kHomePad[] = {
    {"Keypad 4", 0x56, "4", "", "Keypad 4"},
    {"Keypad 5", 0x57, "5", "", "Keypad 5"},
    {"Keypad 6", 0x58, "6", "", "Keypad 6"},
    {"Keypad Minus", 0x4E, "-", "", "Keypad -"},
};

constexpr Key kLowerRow[] = {
    {"Shift", kShiftCode, "shift", "", "Left Shift, Right Shift", 2.3f},
    {"Z", 0x06, "Z", "", "Z"},
    {"X", 0x07, "X", "", "X"},
    {"C", 0x08, "C", "", "C"},
    {"V", 0x09, "V", "", "V"},
    {"B", 0x0B, "B", "", "B"},
    {"N", 0x2D, "N", "", "N"},
    {"M", 0x2E, "M", "", "M"},
    {"Comma", 0x2B, ",", "<", ","},
    {"Period", 0x2F, ".", ">", "."},
    {"Slash", 0x2C, "/", "?", "/"},
    {"Shift", kShiftCode, "shift", "", "", 2.2f},
};
constexpr Key kLowerPad[] = {
    {"Keypad 1", 0x53, "1", "", "Keypad 1"},
    {"Keypad 2", 0x54, "2", "", "Keypad 2"},
    {"Keypad 3", 0x55, "3", "", "Keypad 3"},
    {"Keypad Enter", 0x4C, "enter", "", "Keypad Enter"},
};

constexpr Key kBottomRow[] = {
    {"Caps Lock", kCapsLockCode, "caps lock", "", "CapsLock"},
    {"Option", kOptionCode, "option", "", "Right Alt", 1.2f},
    {"Open Apple", kOpenAppleCode, "\xE2\x8C\x98", "", "Left Alt", 1.5f},
    {"Backquote", 0x32, "`", "~", "`"},
    {"Space", 0x31, "", "", "Space", 4.8f},
    {"Backslash", 0x2A, "\\", "|", "\\"},
    {"Left", 0x3B, "\xE2\x86\x90", "", "Left"},
    {"Right", 0x3C, "\xE2\x86\x92", "", "Right"},
    {"Down", 0x3D, "\xE2\x86\x93", "", "Down"},
    {"Up", 0x3E, "\xE2\x86\x91", "", "Up"},
};
constexpr Key kBottomPad[] = {
    {"Keypad 0", 0x52, "0", "", "Keypad 0", 2.0f},
    {"Keypad Period", 0x41, ".", "", "Keypad ."},
};

constexpr std::span<const Key> kRows[][2] = {{kTopRow, {}},        {kNumberRow, kNumberPad}, {kUpperRow, kUpperPad},
                                             {kHomeRow, kHomePad}, {kLowerRow, kLowerPad},   {kBottomRow, kBottomPad}};
constexpr float kMainWidth = 14.5f, kPadGap = 0.4f;

emu::KeyCap cap_of(const Key& key) {
  emu::KeyCap cap;
  cap.control = control_name(key);
  cap.label = key.legend;
  cap.alt = key.shifted;
  cap.width = key.width;
  cap.sticky = is_modifier(key.code);
  cap.modifier = cap.sticky || key.code == kCapsLockCode || key.code == kResetCode;
  return cap;
}

} // namespace

bool is_modifier(std::uint8_t code) {
  return code == kShiftCode || code == kControlCode || code == kOptionCode || code == kOpenAppleCode;
}

std::span<const Key> keys() {
  static const auto list = [] {
    std::vector<Key> all;
    for (const auto& row : kRows) {
      for (const auto& part : row) {
        for (const Key& key : part) {
          if (key.binding[0] != '\0' || key.code == kResetCode) { // the right Shift is the left one's switch
            all.push_back(key);
          }
        }
      }
    }
    return all;
  }();
  return list;
}

std::string control_name(const Key& key) { return "Key " + std::string(key.name); }

std::vector<emu::KeyboardRow> keyboard_rows() {
  std::vector<emu::KeyboardRow> rows;
  for (const auto& parts : kRows) {
    emu::KeyboardRow row;
    float width = 0.0f;
    if (parts[1].empty()) { // Reset, on its own above 5 and 6
      row.indent = 5.0f;
    }
    for (const Key& key : parts[0]) {
      row.keys.push_back(cap_of(key));
      width += key.width;
    }
    if (!parts[1].empty()) {
      emu::KeyCap gap;
      gap.width = kMainWidth + kPadGap - width;
      row.keys.push_back(gap);
      for (const Key& key : parts[1]) {
        row.keys.push_back(cap_of(key));
      }
    }
    rows.push_back(std::move(row));
  }
  return rows;
}

void add_key_bindings(std::map<std::string, std::string>& bindings) {
  for (const Key& key : keys()) {
    if (key.binding[0] != '\0') {
      bindings[control_name(key)] = key.binding;
    }
  }
}

} // namespace vitrine::cores::apple2gs

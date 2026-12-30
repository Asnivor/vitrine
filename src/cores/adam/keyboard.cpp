// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0
//               src/devices/bus/adamnet/kb.cpp (the keyboard matrix's Y lines and X bits and the key legends)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/adam/keyboard.h"

#include <string_view>

namespace vitrine::cores::adam {

namespace {

using emu::KeyCap;
using emu::KeyLegend;

// MAME's kb.cpp input table, in keytop order. The SmartKey I-VI are named apart from the letter keys.
constexpr std::array<Key, 74> kKeys = {{
    {"Key SmartKey I", 0, 1, "I", ""},
    {"Key SmartKey II", 0, 2, "II", ""},
    {"Key SmartKey III", 0, 3, "III", ""},
    {"Key SmartKey IV", 0, 4, "IV", ""},
    {"Key SmartKey V", 0, 5, "V", ""},
    {"Key SmartKey VI", 0, 6, "VI", ""},
    {"Key WILD CARD", 0, 0, "WILD CARD", ""},
    {"Key UNDO", 0, 7, "UNDO", ""},
    {"Key 1", 1, 0, "1", "!"},
    {"Key 2", 1, 1, "2", "@"},
    {"Key 3", 1, 2, "3", "#"},
    {"Key 4", 1, 3, "4", "$"},
    {"Key 5", 1, 4, "5", "%"},
    {"Key 6", 1, 5, "6", "_"},
    {"Key 7", 1, 6, "7", "&"},
    {"Key 8", 1, 7, "8", "*"},
    {"Key 9", 5, 0, "9", "("},
    {"Key 0", 5, 1, "0", ")"},
    {"Key Minus", 5, 2, "-", "`"},
    {"Key Plus", 5, 3, "+", "="},
    {"Key Caret", 5, 4, "^", "~"},
    {"Key TAB", 2, 0, "TAB", ""},
    {"Key Q", 2, 1, "Q", ""},
    {"Key W", 2, 2, "W", ""},
    {"Key E", 2, 3, "E", ""},
    {"Key R", 2, 4, "R", ""},
    {"Key T", 2, 5, "T", ""},
    {"Key Y", 2, 6, "Y", ""},
    {"Key U", 2, 7, "U", ""},
    {"Key I", 6, 0, "I", ""},
    {"Key O", 6, 1, "O", ""},
    {"Key P", 6, 2, "P", ""},
    {"Key Left Bracket", 6, 3, "[", "{"},
    {"Key Right Bracket", 6, 4, "]", "}"},
    {"Key Backslash", 7, 0, "\\", "|"},
    {"Key A", 3, 0, "A", ""},
    {"Key S", 3, 1, "S", ""},
    {"Key D", 3, 2, "D", ""},
    {"Key F", 3, 3, "F", ""},
    {"Key G", 3, 4, "G", ""},
    {"Key H", 3, 5, "H", ""},
    {"Key J", 3, 6, "J", ""},
    {"Key K", 3, 7, "K", ""},
    {"Key L", 5, 5, "L", ""},
    {"Key SemiColon", 5, 6, ";", ":"},
    {"Key Quote", 5, 7, "'", "\""},
    {"Key RETURN", 6, 7, "RETURN", ""},
    {"Key Z", 4, 0, "Z", ""},
    {"Key X", 4, 1, "X", ""},
    {"Key C", 4, 2, "C", ""},
    {"Key V", 4, 3, "V", ""},
    {"Key B", 4, 4, "B", ""},
    {"Key N", 4, 5, "N", ""},
    {"Key M", 4, 6, "M", ""},
    {"Key Comma", 4, 7, ",", "<"},
    {"Key Period", 6, 5, ".", ">"},
    {"Key Slash", 6, 6, "/", "?"},
    {"Key Space", 7, 4, "SPACE", ""},
    {"Key ESC/WP", 7, 1, "ESC/WP", ""},
    {"Key MOVE/COPY", 7, 5, "MOVE/COPY", ""},
    {"Key STORE/GET", 7, 6, "STORE/GET", ""},
    {"Key CLEAR", 7, 7, "CLEAR", ""},
    {"Key Up", 8, 0, "\xE2\x86\x91", ""},
    {"Key Right", 8, 1, "\xE2\x86\x92", ""},
    {"Key Down", 8, 2, "\xE2\x86\x93", ""},
    {"Key Left", 8, 3, "\xE2\x86\x90", ""},
    {"Key BACKSPACE", 8, 4, "BACKSPACE", ""},
    {"Key INSERT", 8, 5, "INSERT", ""},
    {"Key PRINT", 8, 6, "PRINT", ""},
    {"Key DELETE", 8, 7, "DELETE", ""},
    {"Key CONTROL", 9, 0, "CONTROL", ""},
    {"Key SHIFT", 10, 0, "SHIFT", ""},
    {"Key LOCK", 11, 0, "LOCK", ""},
    {"Key HOME", 12, 0, "HOME", ""},
}};

const Key& find_key(const char* control) {
  for (const auto& key : kKeys) {
    if (std::string_view(key.control) == control) {
      return key;
    }
  }
  return kKeys[0];
}

KeyCap cap(const char* control, float width = 1.0f, bool modifier = false, bool sticky = false) {
  const auto& key = find_key(control);
  KeyCap k;
  k.control = key.control;
  k.label = key.main;
  k.alt = key.alt;
  k.width = width;
  k.modifier = modifier;
  k.sticky = sticky;
  k.legends.push_back({KeyLegend::Place::Main, key.main});
  if (key.alt[0] != '\0') {
    k.legends.push_back({KeyLegend::Place::TopRight, key.alt});
  }
  return k;
}

} // namespace

std::span<const Key> keys() { return kKeys; }

void scan(const emu::InputFrame& input, const std::array<std::size_t, 74>& buttons,
          std::array<std::uint8_t, 13>& rows) {
  rows.fill(0xFF);
  for (std::size_t i = 0; i < kKeys.size(); ++i) {
    if (input.pressed(buttons[i])) {
      const auto& key = kKeys[i];
      rows[static_cast<std::size_t>(key.y)] =
          static_cast<std::uint8_t>(rows[static_cast<std::size_t>(key.y)] & ~(1u << key.bit));
    }
  }
}

std::vector<emu::KeyboardRow> keyboard_rows() {
  std::vector<emu::KeyboardRow> rows(6);
  rows[0].keys = {cap("Key WILD CARD", 1.6f), cap("Key SmartKey I"), cap("Key SmartKey II"), cap("Key SmartKey III"),
                  cap("Key SmartKey IV"),     cap("Key SmartKey V"), cap("Key SmartKey VI"), cap("Key UNDO", 1.2f)};
  rows[1].keys = {cap("Key ESC/WP", 1.4f),
                  cap("Key 1"),
                  cap("Key 2"),
                  cap("Key 3"),
                  cap("Key 4"),
                  cap("Key 5"),
                  cap("Key 6"),
                  cap("Key 7"),
                  cap("Key 8"),
                  cap("Key 9"),
                  cap("Key 0"),
                  cap("Key Minus"),
                  cap("Key Plus"),
                  cap("Key Caret"),
                  cap("Key BACKSPACE", 1.5f)};
  rows[2].keys = {cap("Key TAB", 1.4f),
                  cap("Key Q"),
                  cap("Key W"),
                  cap("Key E"),
                  cap("Key R"),
                  cap("Key T"),
                  cap("Key Y"),
                  cap("Key U"),
                  cap("Key I"),
                  cap("Key O"),
                  cap("Key P"),
                  cap("Key Left Bracket"),
                  cap("Key Right Bracket"),
                  cap("Key Backslash", 1.2f)};
  rows[3].keys = {cap("Key CONTROL", 1.5f, true, true),
                  cap("Key A"),
                  cap("Key S"),
                  cap("Key D"),
                  cap("Key F"),
                  cap("Key G"),
                  cap("Key H"),
                  cap("Key J"),
                  cap("Key K"),
                  cap("Key L"),
                  cap("Key SemiColon"),
                  cap("Key Quote"),
                  cap("Key RETURN", 2.0f)};
  rows[4].keys = {cap("Key SHIFT", 1.8f, true, true),
                  cap("Key Z"),
                  cap("Key X"),
                  cap("Key C"),
                  cap("Key V"),
                  cap("Key B"),
                  cap("Key N"),
                  cap("Key M"),
                  cap("Key Comma"),
                  cap("Key Period"),
                  cap("Key Slash"),
                  cap("Key CLEAR", 1.3f),
                  cap("Key INSERT", 1.2f),
                  cap("Key DELETE", 1.2f)};
  rows[5].keys = {cap("Key LOCK", 1.2f),
                  cap("Key MOVE/COPY", 1.4f),
                  cap("Key STORE/GET", 1.4f),
                  cap("Key Space", 6.0f),
                  cap("Key PRINT", 1.2f),
                  cap("Key HOME", 1.2f),
                  cap("Key Left"),
                  cap("Key Up"),
                  cap("Key Down"),
                  cap("Key Right")};
  return rows;
}

std::map<std::string, std::string> default_bindings() {
  std::map<std::string, std::string> b{
      {"Key RETURN", "Return"},
      {"Key Space", "Space"},
      {"Key TAB", "Tab"},
      {"Key BACKSPACE", "Backspace"},
      {"Key SHIFT", "Left Shift, Right Shift"},
      {"Key CONTROL", "Left Ctrl, Right Ctrl"},
      {"Key LOCK", "CapsLock"},
      {"Key ESC/WP", "Escape"},
      {"Key Minus", "-"},
      {"Key Plus", "="},
      {"Key Caret", "`"},
      {"Key SemiColon", ";"},
      {"Key Quote", "'"},
      {"Key Comma", ","},
      {"Key Period", "."},
      {"Key Slash", "/"},
      {"Key Backslash", "\\"},
      {"Key Left Bracket", "["},
      {"Key Right Bracket", "]"},
      {"Key Up", "Up"},
      {"Key Down", "Down"},
      {"Key Left", "Left"},
      {"Key Right", "Right"},
      {"Key MOVE/COPY", "Insert"},
      {"Key STORE/GET", "Home"},
      {"Key CLEAR", "Page Up"},
      {"Key INSERT", "Delete"},
      {"Key PRINT", "End"},
      {"Key DELETE", "Page Down"},
      {"Key HOME", "Ctrl+Home"},
      {"Key WILD CARD", "Ctrl+7"},
      {"Key UNDO", "Ctrl+8"},
      {"Key SmartKey I", "Ctrl+1"},
      {"Key SmartKey II", "Ctrl+2"},
      {"Key SmartKey III", "Ctrl+3"},
      {"Key SmartKey IV", "Ctrl+4"},
      {"Key SmartKey V", "Ctrl+5"},
      {"Key SmartKey VI", "Ctrl+6"},
  };
  for (char c = '0'; c <= '9'; ++c) {
    b[std::string("Key ") + c] = std::string(1, c);
  }
  for (char c = 'A'; c <= 'Z'; ++c) {
    b[std::string("Key ") + c] = std::string(1, c);
  }
  return b;
}

} // namespace vitrine::cores::adam

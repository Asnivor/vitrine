// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The layout and legends of the CPC 6128's keyboard (the UK one): the shifted symbol above the
// character, words on the grey keys, the function keypad at the right.

#include "cores/amstradcpc/keyboard.h"

#include <string>
#include <string_view>
#include <utility>

namespace vitrine::cores::cpc {

namespace {

using emu::KeyCap;
using emu::KeyLegend;
using emu::KeyboardRow;
using Place = KeyLegend::Place;

constexpr float kGap = 0.25f;  // between the main block and the keypad

KeyCap key(std::string control, std::string main, std::string above = {}, float width = 1.0f) {
  KeyCap k;
  k.control = "Key " + std::move(control);
  k.label = main;
  k.width = width;
  if (!above.empty()) {
    k.legends.push_back({Place::Top, std::move(above)});
  }
  k.legends.push_back({Place::Main, std::move(main)});
  return k;
}

KeyCap word(std::string control, std::string text, float width, bool sticky = false) {
  auto k = key(std::move(control), std::move(text), {}, width);
  k.modifier = true;
  k.sticky = sticky;
  return k;
}

KeyCap gap(float width = kGap) {
  KeyCap k;
  k.width = width;
  return k;
}

KeyboardRow row(std::initializer_list<KeyCap> keys) { return {std::vector<KeyCap>(keys), 0.0f}; }

} // namespace

std::vector<KeyboardRow> keyboard_rows(const std::string& shape) {
  // \xC2\xA3 pound; arrows as on the keys
  std::vector<KeyboardRow> rows = {
      row({word("ESC", "ESC", 1.0f), key("1", "1", "!"), key("2", "2", "\""), key("3", "3", "#"), key("4", "4", "$"),
           key("5", "5", "%"), key("6", "6", "&"), key("7", "7", "'"), key("8", "8", "("), key("9", "9", ")"),
           key("0", "0", "_"), key("Dash", "-", "="), key("Hat", "^", "\xC2\xA3"), word("CLR", "CLR", 1.0f),
           word("DEL", "DEL", 1.0f), gap(), key("F7", "f7"), key("F8", "f8"), key("F9", "f9")}),
      row({word("TAB", "TAB", 1.5f), key("Q", "Q"), key("W", "W"), key("E", "E"), key("R", "R"), key("T", "T"),
           key("Y", "Y"), key("U", "U"), key("I", "I"), key("O", "O"), key("P", "P"), key("@", "@", "|"),
           key("LeftBracket", "[", "{"), word("RETURN", "", 1.5f), gap(), key("F4", "f4"), key("F5", "f5"),
           key("F6", "f6")}),
      row({word("CAPSLOCK", "CAPS LOCK", 1.75f), key("A", "A"), key("S", "S"), key("D", "D"), key("F", "F"),
           key("G", "G"), key("H", "H"), key("J", "J"), key("K", "K"), key("L", "L"), key("Colon", ":", "*"),
           key("SemiColon", ";", "+"), key("RightBracket", "]", "}"), word("RETURN", "RETURN", 1.25f), gap(),
           key("F1", "f1"), key("F2", "f2"), key("F3", "f3")}),
      row({word("SHIFT", "SHIFT", 2.0f, true), key("Z", "Z"), key("X", "X"), key("C", "C"), key("V", "V"),
           key("B", "B"), key("N", "N"), key("M", "M"), key("Comma", ",", "<"), key("Period", ".", ">"),
           key("ForwardSlash", "/", "?"), key("BackSlash", "\\", "`"), word("SHIFT", "SHIFT", 2.0f, true), gap(),
           key("F0", "f0"), key("CURUP", "\xE2\x86\x91"), key("FDOT", "f.")}),
      row({word("CONTROL", "CONTROL", 2.0f, true), word("COPY", "COPY", 1.5f), key("SPACE", "", {}, 8.0f),
           word("ENTER", "ENTER", 3.5f), gap(), key("CURLEFT", "\xE2\x86\x90"), key("CURDOWN", "\xE2\x86\x93"),
           key("CURRIGHT", "\xE2\x86\x92")}),
  };
  // the third colour: the 464's keypad, ENTER and RETURN; the 664's cursor keys
  for (auto& row : rows) {
    for (auto& k : row.keys) {
      const std::string_view c = k.control;
      const bool keypad = c.size() == 6 && c.starts_with("Key F") && c[5] >= '0' && c[5] <= '9';
      const bool cursor = c.starts_with("Key CUR");
      if (shape == "cpc464") {
        k.accent = keypad || c == "Key FDOT" || c == "Key ENTER" || c == "Key RETURN";
        k.modifier = k.modifier && !k.accent;
      } else if (shape == "cpc664") {
        k.accent = cursor;
      }
    }
  }
  return rows;
}

// Read from a photograph of the machine: F0 to F4 down the left, the cursor keys as a diamond at the right between
// DEL and RETURN, the keypad's full stop beside the left SHIFT, ENTER at the left of the space bar.
std::vector<KeyboardRow> kc_compact_keyboard_rows() {
  constexpr float kBlockGap = 0.4f;
  return {
      row({key("F0", "F0"), gap(kBlockGap), word("ESC", "ESC", 1.0f), key("1", "1", "!"), key("2", "2", "\""),
           key("3", "3", "#"), key("4", "4", "$"), key("5", "5", "%"), key("6", "6", "&"), key("7", "7", "'"),
           key("8", "8", "("), key("9", "9", ")"), key("0", "0", "_"), key("Dash", "-", "="),
           key("Hat", "\xE2\x86\x91", "\xC2\xA3"), word("CLR", "CLR", 1.0f), gap(kBlockGap + 0.2f),
           word("DEL", "DEL", 1.6f)}),
      row({key("F1", "F1"), gap(kBlockGap + 0.5f), word("TAB", "TAB", 1.0f), key("Q", "Q"), key("W", "W"),
           key("E", "E"), key("R", "R"), key("T", "T"), key("Y", "Y"), key("U", "U"), key("I", "I"), key("O", "O"),
           key("P", "P"), key("@", "@", "|"), key("LeftBracket", "[", "{"), gap(kBlockGap + 1.0f),
           key("CURUP", "\xE2\x86\x91")}),
      row({key("F2", "F2"), gap(kBlockGap + 0.5f), word("CAPSLOCK", "CAPS LOCK", 1.25f), key("A", "A"), key("S", "S"),
           key("D", "D"), key("F", "F"), key("G", "G"), key("H", "H"), key("J", "J"), key("K", "K"), key("L", "L"),
           key("Colon", ":", "*"), key("SemiColon", ";", "+"), key("RightBracket", "]", "}"),
           gap(kBlockGap + 0.25f), key("CURLEFT", "\xE2\x86\x90"), key("CURRIGHT", "\xE2\x86\x92")}),
      row({key("F3", "F3"), gap(kBlockGap), key("FDOT", "."), word("SHIFT", "SHIFT", 1.25f, true), key("Z", "Z"),
           key("X", "X"), key("C", "C"), key("V", "V"), key("B", "B"), key("N", "N"), key("M", "M"),
           key("Comma", ",", "<"), key("Period", ".", ">"), key("ForwardSlash", "/", "?"),
           word("SHIFT", "SHIFT", 1.5f, true), gap(kBlockGap + 0.75f), key("CURDOWN", "\xE2\x86\x93")}),
      row({key("F4", "F4"), gap(kBlockGap + 0.75f), word("ENTER", "ENTER", 1.0f), word("CONTROL", "CTRL", 1.0f, true),
           key("SPACE", "", {}, 8.0f), word("COPY", "COPY", 1.0f), key("BackSlash", "\\", "`"),
           gap(kBlockGap + 1.45f), word("RETURN", "RETURN", 1.6f)}),
  };
}

bool kc_compact_has_key(std::string_view control) {
  return !(control.size() == 6 && control.starts_with("Key F") && control[5] >= '5' && control[5] <= '9');
}

} // namespace vitrine::cores::cpc

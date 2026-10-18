// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The BBC Micro's keyboard: the matrix positions (from b2's keys.inl and the Advanced User Guide's
// table) and the layout and legends of the UK Model B's keys.

#include "cores/bbcmicro/keyboard.h"

#include <array>
#include <utility>

namespace vitrine::cores::bbc {

namespace {

constexpr std::array<Key, 92> kKeys = {{
    {"Key f0", 0x20}, {"Key f1", 0x71}, {"Key f2", 0x72}, {"Key f3", 0x73}, {"Key f4", 0x14},
    {"Key f5", 0x74}, {"Key f6", 0x75}, {"Key f7", 0x16}, {"Key f8", 0x76}, {"Key f9", 0x77},
    {"Key BREAK", -1},
    {"Key ESCAPE", 0x70}, {"Key 1", 0x30}, {"Key 2", 0x31}, {"Key 3", 0x11}, {"Key 4", 0x12},
    {"Key 5", 0x13}, {"Key 6", 0x34}, {"Key 7", 0x24}, {"Key 8", 0x15}, {"Key 9", 0x26}, {"Key 0", 0x27},
    {"Key Minus", 0x17}, {"Key Caret", 0x18}, {"Key Backslash", 0x78}, {"Key Left", 0x19}, {"Key Right", 0x79},
    {"Key TAB", 0x60}, {"Key Q", 0x10}, {"Key W", 0x21}, {"Key E", 0x22}, {"Key R", 0x33}, {"Key T", 0x23},
    {"Key Y", 0x44}, {"Key U", 0x35}, {"Key I", 0x25}, {"Key O", 0x36}, {"Key P", 0x37}, {"Key At", 0x47},
    {"Key LeftBracket", 0x38}, {"Key Underscore", 0x28}, {"Key Up", 0x39}, {"Key Down", 0x29},
    {"Key CAPS LOCK", 0x40}, {"Key CTRL", 0x01}, {"Key A", 0x41}, {"Key S", 0x51}, {"Key D", 0x32},
    {"Key F", 0x43}, {"Key G", 0x53}, {"Key H", 0x54}, {"Key J", 0x45}, {"Key K", 0x46}, {"Key L", 0x56},
    {"Key SemiColon", 0x57}, {"Key Colon", 0x48}, {"Key RightBracket", 0x58}, {"Key RETURN", 0x49},
    {"Key SHIFT LOCK", 0x50}, {"Key SHIFT", 0x00}, {"Key Z", 0x61}, {"Key X", 0x42}, {"Key C", 0x52},
    {"Key V", 0x63}, {"Key B", 0x64}, {"Key N", 0x55}, {"Key M", 0x65}, {"Key Comma", 0x66},
    {"Key Period", 0x67}, {"Key Slash", 0x68}, {"Key DELETE", 0x59}, {"Key COPY", 0x69}, {"Key SPACE", 0x62},
    {"Key Keypad 0", 0x6A, true}, {"Key Keypad 1", 0x6B, true}, {"Key Keypad 2", 0x7C, true},
    {"Key Keypad 3", 0x6C, true}, {"Key Keypad 4", 0x7A, true}, {"Key Keypad 5", 0x7B, true},
    {"Key Keypad 6", 0x1A, true}, {"Key Keypad 7", 0x1B, true}, {"Key Keypad 8", 0x2A, true},
    {"Key Keypad 9", 0x2B, true}, {"Key Keypad Plus", 0x3A, true}, {"Key Keypad Minus", 0x3B, true},
    {"Key Keypad Star", 0x5B, true}, {"Key Keypad Slash", 0x4A, true}, {"Key Keypad Hash", 0x5A, true},
    {"Key Keypad Comma", 0x5C, true}, {"Key Keypad Stop", 0x4C, true}, {"Key Keypad DELETE", 0x4B, true},
    {"Key Keypad RETURN", 0x3C, true},
}};

using emu::KeyCap;
using emu::KeyLegend;
using emu::KeyboardRow;
using Place = KeyLegend::Place;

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

// a key with a word on it (ESCAPE, SHIFT): the same dark plastic as the others, the word small
KeyCap word(std::string control, std::string text, float width, bool sticky = false) {
  auto k = key(std::move(control), std::move(text), {}, width);
  k.modifier = true;
  k.sticky = sticky;
  return k;
}

// the red function keys
KeyCap red(int n) {
  auto k = key("f" + std::to_string(n), "f" + std::to_string(n));
  k.accent = true;
  return k;
}

KeyCap gap(float width) {
  KeyCap k;
  k.width = width;
  return k;
}

} // namespace

std::span<const Key> keys() { return kKeys; }

std::vector<KeyboardRow> keyboard_rows(const std::string& shape) {
  // \xC2\xA3 pound; the arrows as on the keys
  std::vector<KeyboardRow> rows = {
      {{gap(1.5f), red(0), red(1), red(2), red(3), red(4), red(5), red(6), red(7), red(8), red(9),
        word("BREAK", "BREAK", 1.0f)},
       0.0f},
      {{word("ESCAPE", "ESCAPE", 1.0f), key("1", "1", "!"), key("2", "2", "\""), key("3", "3", "#"),
        key("4", "4", "$"), key("5", "5", "%"), key("6", "6", "&"), key("7", "7", "'"), key("8", "8", "("),
        key("9", "9", ")"), key("0", "\xC3\x98"), key("Minus", "-", "="), key("Caret", "^", "~"),
        key("Backslash", "\\", "|"), key("Left", "\xE2\x86\x90"), key("Right", "\xE2\x86\x92")},
       0.0f},
      {{word("TAB", "TAB", 1.5f), key("Q", "Q"), key("W", "W"), key("E", "E"), key("R", "R"), key("T", "T"),
        key("Y", "Y"), key("U", "U"), key("I", "I"), key("O", "O"), key("P", "P"), key("At", "@"),
        key("LeftBracket", "[", "{"), key("Underscore", "_", "\xC2\xA3"), key("Up", "\xE2\x86\x91"),
        key("Down", "\xE2\x86\x93")},
       0.0f},
      {{word("CAPS LOCK", "CAPS LOCK", 1.0f), word("CTRL", "CTRL", 1.0f, true), key("A", "A"), key("S", "S"),
        key("D", "D"), key("F", "F"), key("G", "G"), key("H", "H"), key("J", "J"), key("K", "K"), key("L", "L"),
        key("SemiColon", ";", "+"), key("Colon", ":", "*"), key("RightBracket", "]", "}"),
        word("RETURN", "RETURN", 2.0f)},
       0.0f},
      {{word("SHIFT LOCK", "SHIFT LOCK", 1.0f), word("SHIFT", "SHIFT", 1.5f, true), key("Z", "Z"), key("X", "X"),
        key("C", "C"), key("V", "V"), key("B", "B"), key("N", "N"), key("M", "M"), key("Comma", ",", "<"),
        key("Period", ".", ">"), key("Slash", "/", "?"), word("SHIFT", "SHIFT", 1.5f, true),
        word("DELETE", "DELETE", 1.0f), word("COPY", "COPY", 1.0f)},
       0.0f},
      {{key("SPACE", "", {}, 9.0f)}, 3.5f},
  };
  if (shape == "master" || shape == "compact") {
    // the Master's numeric keypad, at the right (as the Master 128's photograph has it)
    const auto pad = [](std::string c, std::string t, float width = 1.0f) {
      return key("Keypad " + std::move(c), std::move(t), {}, width);
    };
    const auto add = [&](std::size_t r, std::initializer_list<KeyCap> ks) {
      rows[r].keys.push_back(gap(0.5f));
      for (const auto& k : ks) {
        rows[r].keys.push_back(k);
      }
    };
    add(0, {pad("Plus", "+"), pad("Minus", "-"), pad("Slash", "/"), pad("Star", "*")});
    add(1, {pad("7", "7"), pad("8", "8"), pad("9", "9"), pad("Hash", "#")});
    add(2, {pad("4", "4"), pad("5", "5"), pad("6", "6"), pad("DELETE", "DELETE")});
    add(3, {pad("1", "1"), pad("2", "2"), pad("3", "3"), pad("Comma", ",")});
    add(4, {pad("0", "0"), pad("Stop", "."), pad("RETURN", "RETURN", 2.0f)});
  }
  return rows;
}

} // namespace vitrine::cores::bbc

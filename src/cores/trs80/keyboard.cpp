// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Juergen Buchmueller, Robbbert
// Derived from: MAME @ db241df3f0 src/mame/trs/trs80.cpp and trs80m3.cpp (the keyboard matrix's rows and bits)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The TRS-80's keyboard: a scanned matrix, not an ASCII encoder. The ROM writes an address in
// &3800-&38FF whose bits 0-7 each select a row, and reads the columns' lines: a pressed key grounds
// its column's line, so the bit reads 1 (the board's pull-ups). The rows and bits are the
// schematic's (the Model I handbook's keyboard schematic; MAME's trs80 driver has the same matrix).

#include "cores/trs80/keyboard.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>

namespace vitrine::cores::trs80 {

namespace {

using emu::KeyCap;
using emu::KeyLegend;
using emu::KeyboardRow;
using Place = KeyLegend::Place;

// The Model I's 53 keys: the letters alphabetically (three rows of nine), the digits, the punctuation,
// the control keys, and the two shifts.
constexpr Key kKeys[] = {
    {"Key @", 0, 0},
    {"Key A", 0, 1}, {"Key B", 0, 2}, {"Key C", 0, 3}, {"Key D", 0, 4}, {"Key E", 0, 5}, {"Key F", 0, 6},
    {"Key G", 0, 7},
    {"Key H", 1, 0}, {"Key I", 1, 1}, {"Key J", 1, 2}, {"Key K", 1, 3}, {"Key L", 1, 4}, {"Key M", 1, 5},
    {"Key N", 1, 6}, {"Key O", 1, 7},
    {"Key P", 2, 0}, {"Key Q", 2, 1}, {"Key R", 2, 2}, {"Key S", 2, 3}, {"Key T", 2, 4}, {"Key U", 2, 5},
    {"Key V", 2, 6}, {"Key W", 2, 7},
    {"Key X", 3, 0}, {"Key Y", 3, 1}, {"Key Z", 3, 2},
    {"Key Up", 6, 3, 3, 3}, {"Key Down", 6, 4, 3, 4}, {"Key Left", 6, 5, 3, 5}, {"Key Right", 6, 6, 3, 6},
    {"Key Underscore", 3, 7},
    {"Key 0", 4, 0}, {"Key 1", 4, 1}, {"Key 2", 4, 2}, {"Key 3", 4, 3}, {"Key 4", 4, 4}, {"Key 5", 4, 5},
    {"Key 6", 4, 6}, {"Key 7", 4, 7},
    {"Key 8", 5, 0}, {"Key 9", 5, 1}, {"Key Colon", 5, 2}, {"Key Semicolon", 5, 3}, {"Key Comma", 5, 4},
    {"Key Minus", 5, 5}, {"Key Period", 5, 6}, {"Key Slash", 5, 7},
    {"Key Enter", 6, 0}, {"Key Clear", 6, 1}, {"Key Break", 6, 2}, {"Key Space", 6, 7},
    {"Key Shift", 7, 0},
};

KeyCap key(std::string control, std::string main, std::string above = {}, float width = 1.0f) {
  KeyCap k;
  k.control = "Key " + std::move(control);
  k.label = std::move(main);
  k.width = width;
  k.legends.push_back({Place::Main, k.label});
  if (!above.empty()) {
    k.legends.push_back({Place::Top, std::move(above)});
  }
  return k;
}

KeyCap word(std::string control, std::string text, float width = 1.0f) {
  KeyCap k = key(std::move(control), std::move(text), {}, width);
  k.legends.clear();
  k.legends.push_back({Place::Main, k.label});
  k.modifier = true;
  return k;
}

} // namespace

std::span<const Key> keys() { return kKeys; }

std::span<const Key> model4_keys() {
  static constexpr Key kModel4Keys[] = {
      {"Key Right Shift", 7, 1}, {"Key Control", 7, 2}, {"Key Caps", 7, 3},
      {"Key F1", 7, 4},          {"Key F2", 7, 5},      {"Key F3", 7, 6},
  };
  return kModel4Keys;
}

std::span<const Key> genie_keys(bool numeric) {
  constexpr std::size_t kFunctionKeys = 4;
  static const std::vector<Key> kGenieKeys = [] {
    std::vector<Key> made;
    for (Key k : kKeys) {
      if (std::string_view(k.control) == "Key Underscore") {
        continue;
      }
      k.row2 = 0xFF;
      made.push_back(k);
    }
    // (the bits from MAME's trs80.cpp, "sys80 mkII")
    made.push_back({"Key F1", 3, 7});
    made.push_back({"Key F2", 3, 4});
    made.push_back({"Key F3", 3, 5});
    made.push_back({"Key F4", 3, 6});
    return made;
  }();
  const std::span<const Key> all(kGenieKeys);
  return numeric ? all : all.first(all.size() - kFunctionKeys);
}

// From photographs of the System 80 in its three cases (Mark I with TAB and CLEAR, the blue label and the Mark II).
std::vector<KeyboardRow> genie_keyboard_rows(GenieKeyboard keyboard) {
  const bool words = keyboard == GenieKeyboard::VideoGenie;
  const bool numeric = keyboard == GenieKeyboard::GenieII;
  const KeyCap up = words ? word("Up", "ESC") : key("Up", "\xE2\x86\x91");
  const KeyCap down = words ? word("Down", "CTRL") : key("Down", "\xE2\x86\x93");
  const KeyCap left = words ? word("Left", "BACK") : key("Left", "\xE2\x86\x90");
  const KeyCap right = words ? word("Right", "TAB") : key("Right", "\xE2\x86\x92");
  const KeyCap clear = word("Clear", "CLEAR");
  const auto gap = [](float width) {
    KeyCap k;
    k.width = width;
    return k;
  };
  constexpr float kKeypadAt = 15.0f;
  const auto with_pad = [&](KeyboardRow row, std::initializer_list<KeyCap> pad) {
    if (numeric) {
      float width = row.indent;
      for (const auto& k : row.keys) {
        width += k.width;
      }
      row.keys.push_back(gap(kKeypadAt - width));
      row.keys.insert(row.keys.end(), pad);
    }
    return row;
  };
  std::vector<KeyboardRow> rows;
  rows.push_back(with_pad({{word("Page", "PAGE")}, 10.5f},
                          {word("F1", "F1"), word("F2", "F2"), word("F3", "F3"), word("F4", "F4")}));
  KeyboardRow digits{{key("1", "1", "!"), key("2", "2", "\""), key("3", "3", "#"), key("4", "4", "$"),
                      key("5", "5", "%"), key("6", "6", "&"), key("7", "7", "'"), key("8", "8", "("),
                      key("9", "9", ")"), key("0", "0"), key("Colon", ":", "*"), key("Minus", "-", "="),
                      word("Break", "BREAK")},
                     0.5f};
  KeyboardRow top{{up, key("Q", "Q"), key("W", "W"), key("E", "E"), key("R", "R"), key("T", "T"), key("Y", "Y"),
                   key("U", "U"), key("I", "I"), key("O", "O"), key("P", "P"), key("@", "@")},
                  0.25f};
  KeyboardRow middle{{down, key("A", "A"), key("S", "S"), key("D", "D"), key("F", "F"), key("G", "G"), key("H", "H"),
                      key("J", "J"), key("K", "K"), key("L", "L"), key("Semicolon", ";", "+"),
                      word("Enter", "NEW LINE", 2.25f)},
                     0.25f};
  KeyboardRow bottom{{word("Shift", "SHIFT", 1.75f), key("Z", "Z"), key("X", "X"), key("C", "C"), key("V", "V"),
                      key("B", "B"), key("N", "N"), key("M", "M"), key("Comma", ",", "<"), key("Period", ".", ">"),
                      key("Slash", "/", "?")},
                     0.0f};
  if (words) {
    top.keys.push_back(clear);
    bottom.keys.push_back(left);
    bottom.keys.push_back(right);
  } else {
    digits.keys.push_back(clear);
    top.keys.push_back(left);
    top.keys.push_back(right);
    bottom.keys.push_back(word("Shift", "SHIFT", 1.75f));
  }
  rows.push_back(with_pad(std::move(digits), {key("7", "7"), key("8", "8"), key("9", "9")}));
  rows.push_back(with_pad(std::move(top), {key("4", "4"), key("5", "5"), key("6", "6")}));
  rows.push_back(with_pad(std::move(middle), {key("1", "1"), key("2", "2"), key("3", "3")}));
  rows.push_back(with_pad(std::move(bottom), {key("0", "0"), key("Period", "."), word("Enter", "ENTER")}));
  rows.push_back({{word("Space", "", 8.0f)}, 2.25f});
  return rows;
}

std::span<const Key> lnw80_keys() {
  static const std::vector<Key> kLnw80Keys = [] {
    std::vector<Key> made(std::begin(kKeys), std::end(kKeys));
    for (Key& k : made) {
      k.row2 = 0xFF;
    }
    // (the bits from MAME's lnw80.cpp)
    made.push_back({"Key F1", 3, 4});
    made.push_back({"Key F2", 3, 6});
    made.push_back({"Key Control", 7, 4});
    return made;
  }();
  return kLnw80Keys;
}

// The Model III's shape, which the LNW80's 62 keys and keypad share, with its own keys where its manual names them:
// the underscore left of the down arrow, CONTROL, F1 and F2, and the HIGH/LOW key.
std::vector<KeyboardRow> lnw80_keyboard_rows() {
  auto rows = keyboard_rows(true);
  auto& bottom = rows[4];
  bottom.keys.insert(bottom.keys.begin(), {word("Control", "CTRL", 1.5f), key("Underscore", "_")});
  bottom.keys.push_back(word("F1", "F1"));
  bottom.keys.push_back(word("F2", "F2"));
  bottom.keys.push_back(word("High Low", "HI/LO", 1.5f));
  bottom.indent = 0.25f;
  return rows;
}

std::span<const Key> aster_keys() {
  static const std::vector<Key> kAsterKeys = [] {
    std::vector<Key> made(std::begin(kKeys), std::end(kKeys));
    for (Key& k : made) {
      k.row2 = 0xFF;
    }
    // (Fred Jan Kraan's ports_MMDevices.txt; the boot ROM reads CTRL on bit 4)
    made.insert(made.end(), {{"Key Left Bracket", 3, 3},
                             {"Key Backslash", 3, 4},
                             {"Key Right Bracket", 3, 5},
                             {"Key Caret", 3, 6},
                             {"Key Escape", 7, 1},
                             {"Key F1", 7, 2},
                             {"Key F2", 7, 3},
                             {"Key Control", 7, 4},
                             {"Key F3", 7, 5},
                             {"Key F4", 7, 6}});
    return made;
  }();
  return kAsterKeys;
}

// From photographs of the CT-80's keyboard. TAB is taken to be a second right arrow and DEL the underscore, whose codes
// those are; the blank key beside the 1 is left out, as nothing found says what it does.
std::vector<KeyboardRow> aster_keyboard_rows() {
  const auto gap = [](float width) {
    KeyCap k;
    k.width = width;
    return k;
  };
  KeyCap reset;
  reset.control = "Reset";
  reset.label = "RESET";
  reset.legends.push_back({Place::Main, reset.label});
  reset.modifier = true;
  const KeyCap up = key("Up", "\xE2\x86\x91");
  const KeyCap down = key("Down", "\xE2\x86\x93");
  const KeyCap left = key("Left", "\xE2\x86\x90");
  const KeyCap right = key("Right", "\xE2\x86\x92");
  std::vector<KeyboardRow> rows;
  rows.push_back({{reset, gap(1.0f), key("1", "1", "!"), key("2", "2", "\""), key("3", "3", "#"), key("4", "4", "$"),
                   key("5", "5", "%"), key("6", "6", "&"), key("7", "7", "'"), key("8", "8", "("), key("9", "9", ")"),
                   key("0", "0"), key("Colon", ":", "*"), key("Backslash", "\\", "|"), word("Clear", "CLEAR"),
                   word("Break", "BREAK"), reset, gap(1.0f), key("7", "7"), key("8", "8"), key("9", "9"),
                   word("F1", "F1")},
                  0.0f});
  rows.push_back({{up, word("Right", "TAB"), key("Q", "Q"), key("W", "W"), key("E", "E"), key("R", "R"), key("T", "T"),
                   key("Y", "Y"), key("U", "U"), key("I", "I"), key("O", "O"), key("P", "P"), key("@", "@", "`"),
                   key("Caret", "^", "~"), left, right, gap(1.5f), key("4", "4"), key("5", "5"), key("6", "6"),
                   word("F2", "F2")},
                  0.5f});
  rows.push_back({{down, word("Control", "CTRL"), key("A", "A"), key("S", "S"), key("D", "D"), key("F", "F"),
                   key("G", "G"), key("H", "H"), key("J", "J"), key("K", "K"), key("L", "L"), key("Minus", "-", "="),
                   key("Semicolon", ";", "+"), word("Underscore", "DEL"), word("Enter", "", 2.0f), gap(1.5f),
                   key("1", "1"), key("2", "2"), key("3", "3"), word("F3", "F3")},
                  0.5f});
  rows.push_back({{word("Shift Lock", "LOCK"), word("Shift", "SHIFT", 1.5f), key("Z", "Z"), key("X", "X"),
                   key("C", "C"), key("V", "V"), key("B", "B"), key("N", "N"), key("M", "M"), key("Comma", ",", "<"),
                   key("Period", ".", ">"), key("Slash", "/", "?"), word("Shift", "SHIFT", 1.5f),
                   key("Left Bracket", "[", "{"), key("Right Bracket", "]", "}"), gap(1.5f), key("0", "0"),
                   key("Period", "."), word("Enter", ""), word("F4", "F4")},
                  0.5f});
  rows.push_back({{word("Escape", "ESC"), word("Space", "", 8.0f)}, 3.0f});
  return rows;
}

std::span<const Key> meritum_keys() {
  static const std::vector<Key> kMeritumKeys = [] {
    std::vector<Key> made(std::begin(kKeys), std::end(kKeys));
    for (Key& key : made) {
      key.row2 = 0xFF;
    }
    made.push_back({"Key Control", 7, 1});
    return made;
  }();
  return kMeritumKeys;
}

// From photographs of both models and a drawing of the II's keys on Wikimedia Commons. With SHIFT, nine letters are
// Poland's own.
std::vector<KeyboardRow> meritum_keyboard_rows() {
  const KeyCap up = key("Up", "\xE2\x86\x91");
  const KeyCap down = key("Down", "\xE2\x86\x93");
  const KeyCap left = key("Left", "\xE2\x86\x90");
  const KeyCap right = key("Right", "\xE2\x86\x92");
  std::vector<KeyboardRow> rows;
  rows.push_back({{key("1", "1", "!", 1.5f), key("2", "2", "\""), key("3", "3", "#"), key("4", "4", "$"),
                   key("5", "5", "%"), key("6", "6", "&"), key("7", "7", "'"), key("8", "8", "("), key("9", "9", ")"),
                   key("0", "0"), key("Minus", "-", "="), key("Semicolon", ";", "+"), key("Colon", ":", "*"),
                   word("NMI", "NMI")},
                  0.0f});
  rows.push_back({{up, key("Q", "Q"), key("W", "W"), key("E", "E", "\xC4\x98"), key("R", "R"), key("T", "T"),
                   key("Y", "Y"), key("U", "U"), key("I", "I"), key("O", "O", "\xC3\x93"), key("P", "P"), left, down,
                   word("Enter", "ENTER", 1.5f)},
                  0.0f});
  rows.push_back({{word("Control", "CTRL", 1.5f), key("A", "A", "\xC4\x84"), key("S", "S", "\xC5\x9A"), key("D", "D"),
                   key("F", "F"), key("G", "G"), key("H", "H"), key("J", "J"), key("K", "K"),
                   key("L", "L", "\xC5\x81"), key("@", "@"), right, word("Clear", "CLEAR"), word("Break", "BREAK")},
                  0.0f});
  rows.push_back({{word("Shift", "SHIFT"), key("Z", "Z", "\xC5\xBB"), key("X", "X", "\xC5\xB9"),
                   key("C", "C", "\xC4\x86"), key("V", "V"), key("B", "B"), key("N", "N", "\xC5\x83"), key("M", "M"),
                   key("Comma", ",", "<"), key("Period", ".", ">"), key("Slash", "/", "?"), word("Shift", "SHIFT")},
                  1.0f});
  rows.push_back({{word("Space", "", 8.0f)}, 3.0f});
  return rows;
}

// From the keyboard map in the Model 4 Technical Reference Manual (Appendix D): the Model III's main keys and keypad,
// the keypad a row lower with F1 to F3 above it, and CTRL and CAPS either side of the space bar.
std::vector<KeyboardRow> model4_keyboard_rows() {
  auto rows = keyboard_rows(true);
  constexpr std::size_t kPadKeys = 3;
  std::vector<KeyCap> pad = {word("F1", "F1"), word("F2", "F2"), word("F3", "F3")};
  for (std::size_t r = 0; r + 1 < rows.size(); ++r) {
    auto& row = rows[r].keys;
    const auto first = row.end() - static_cast<std::ptrdiff_t>(kPadKeys);
    std::swap_ranges(first, row.end(), pad.begin());
  }
  for (auto& cap : rows[3].keys) {
    if (cap.control == "Key Shift" && &cap != &rows[3].keys.front()) {
      cap.control = "Key Right Shift";
    }
  }
  KeyCap gap;
  gap.width = 14.0f - 12.0f + 0.6f;
  rows[4] = {{word("Control", "CTRL", 1.5f), word("Space", "", 7.0f), word("Caps", "CAPS", 1.5f), gap, pad[0], pad[1],
              pad[2]},
             2.0f};
  return rows;
}

std::vector<KeyboardRow> keyboard_rows(bool model_iii) {
  const std::string up = "\xE2\x86\x91";    // ↑
  const std::string down = "\xE2\x86\x93";  // ↓
  const std::string left = "\xE2\x86\x90";  // ←
  const std::string right = "\xE2\x86\x92"; // →
  auto arrow = [](std::string control, std::string glyph) {
    KeyCap k;
    k.control = "Key " + control;
    k.label = glyph;
    k.legends.push_back({Place::Main, glyph});
    return k;
  };
  // As on the machine: the Model I's 53 keys in four staggered rows and the space bar (the arrows at the rows' ends,
  // CLEAR beside ENTER), and on the Model III the 12-key numeric keypad to the right, wired in parallel with the
  // main keys (TRS-80 Micro Computer Technical Reference Handbook; Model III Technical Reference Manual).
  const auto gap = [](float width) {
    KeyCap k;
    k.width = width;
    return k;
  };
  // the keypad's keys after a row, the row first padded out to the keyboard's width (14 keys)
  const auto with_pad = [&](std::vector<KeyCap> row, float row_width, std::initializer_list<KeyCap> pad) {
    if (model_iii) {
      row.push_back(gap(14.0f - row_width + 0.6f));
      row.insert(row.end(), pad);
    }
    return row;
  };
  std::vector<KeyboardRow> rows;
  rows.push_back({with_pad({key("1", "1", "!"), key("2", "2", "\""), key("3", "3", "#"), key("4", "4", "$"),
                            key("5", "5", "%"), key("6", "6", "&"), key("7", "7", "'"), key("8", "8", "("),
                            key("9", "9", ")"), key("0", "0"), key("Colon", ":", "*"), key("Minus", "-", "="),
                            word("Break", "BREAK", 1.5f)},
                           0.5f + 13.5f, {key("7", "7"), key("8", "8"), key("9", "9")}),
                  0.5f});
  rows.push_back({with_pad({arrow("Up", up), key("Q", "Q"), key("W", "W"), key("E", "E"), key("R", "R"),
                            key("T", "T"), key("Y", "Y"), key("U", "U"), key("I", "I"), key("O", "O"),
                            key("P", "P"), key("@", "@"), arrow("Left", left), arrow("Right", right)},
                           14.0f, {key("4", "4"), key("5", "5"), key("6", "6")}),
                  0.0f});
  rows.push_back({with_pad({arrow("Down", down), key("A", "A"), key("S", "S"), key("D", "D"), key("F", "F"),
                            key("G", "G"), key("H", "H"), key("J", "J"), key("K", "K"), key("L", "L"),
                            key("Semicolon", ";", "+"), word("Enter", "ENTER", 1.5f), word("Clear", "CLEAR", 1.5f)},
                           14.0f, {key("1", "1"), key("2", "2"), key("3", "3")}),
                  0.0f});
  rows.push_back({with_pad({word("Shift", "SHIFT", 1.75f), key("Z", "Z"), key("X", "X"), key("C", "C"),
                            key("V", "V"), key("B", "B"), key("N", "N"), key("M", "M"), key("Comma", ",", "<"),
                            key("Period", ".", ">"), key("Slash", "/", "?"), word("Shift", "SHIFT", 1.75f)},
                           0.25f + 13.5f, {key("0", "0"), key("Period", "."), word("Enter", "ENTER")}),
                  0.25f});
  rows.push_back({{word("Space", "", 8.0f)}, 3.0f});
  return rows;
}

} // namespace vitrine::cores::trs80
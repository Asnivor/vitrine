// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/mame/eaca/cgenie.cpp (the PORT_START("KEY.n") keyboard matrix: each key's
//               row and bit)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The Colour Genie's keyboard: the scanned matrix of MAME's cgenie driver (GPL-2.0-or-later, Dirk
// Best), laid out as the machine's own rows for the on-screen keyboard. The matrix's rows and bits
// are the schematic's: the ROM writes a row-select byte in &F800-&F8FF and reads the columns, a
// pressed key reading 1.

#include "cores/cgenie/keyboard.h"

#include <array>
#include <string>

namespace vitrine::cores::cgenie {

namespace {

using emu::KeyboardRow;
using emu::KeyCap;
using emu::KeyLegend;
using Place = KeyLegend::Place;

// The matrix: letters alphabetically in three rows of eight, then X, Y, Z and the function keys,
// then the digits and symbols, the editing keys, and the modifiers. Row 3 bit 3 and row 7 bits 2,
// 5 and 6 are wired on the board but have no key; row 7 bit 7 is the light-pen input marked L.P.
constexpr Key kKeys[] = {
    {"Key @", 0, 0},      {"Key A", 0, 1},       {"Key B", 0, 2},         {"Key C", 0, 3},     {"Key D", 0, 4},
    {"Key E", 0, 5},      {"Key F", 0, 6},       {"Key G", 0, 7},         {"Key H", 1, 0},     {"Key I", 1, 1},
    {"Key J", 1, 2},      {"Key K", 1, 3},       {"Key L", 1, 4},         {"Key M", 1, 5},     {"Key N", 1, 6},
    {"Key O", 1, 7},      {"Key P", 2, 0},       {"Key Q", 2, 1},         {"Key R", 2, 2},     {"Key S", 2, 3},
    {"Key T", 2, 4},      {"Key U", 2, 5},       {"Key V", 2, 6},         {"Key W", 2, 7},     {"Key X", 3, 0},
    {"Key Y", 3, 1},      {"Key Z", 3, 2},       {"Key F1", 3, 4},        {"Key F2", 3, 5},    {"Key F3", 3, 6},
    {"Key F4", 3, 7},     {"Key 0", 4, 0},       {"Key 1", 4, 1},         {"Key 2", 4, 2},     {"Key 3", 4, 3},
    {"Key 4", 4, 4},      {"Key 5", 4, 5},       {"Key 6", 4, 6},         {"Key 7", 4, 7},     {"Key 8", 5, 0},
    {"Key 9", 5, 1},      {"Key Colon", 5, 2},   {"Key Semicolon", 5, 3}, {"Key Comma", 5, 4}, {"Key Minus", 5, 5},
    {"Key Period", 5, 6}, {"Key Slash", 5, 7},   {"Key Return", 6, 0},    {"Key Clear", 6, 1}, {"Key Break", 6, 2},
    {"Key Up", 6, 3},     {"Key Down", 6, 4},    {"Key Left", 6, 5},      {"Key Right", 6, 6}, {"Key Space", 6, 7},
    {"Key Shift", 7, 0},  {"Key Mod Sel", 7, 1}, {"Key Rpt", 7, 3},       {"Key Ctrl", 7, 4},  {"Key L.P.", 7, 7},
};

KeyCap key(std::string control, std::string main, std::string above = {}, float width = 1.0f) {
  KeyCap k;
  k.control = std::move(control);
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

KeyCap gap(float width) {
  KeyCap k;
  k.width = width;
  return k;
}

} // namespace

std::span<const Key> keys() { return kKeys; }

std::vector<KeyboardRow> keyboard_rows() {
  const std::string up = "\xE2\x86\x91";    // ↑
  const std::string down = "\xE2\x86\x93";  // ↓
  const std::string left = "\xE2\x86\x90";  // ←
  const std::string right = "\xE2\x86\x92"; // →
  auto arrow = [](std::string control, std::string glyph) {
    KeyCap k;
    k.control = std::move(control);
    k.label = glyph;
    k.legends.push_back({Place::Main, std::move(glyph)});
    return k;
  };
  // The Colour Genie's rows, left to right as on the machine (from two photographs, ui/models/README.md's and
  // "C genie.jpg" on Wikimedia Commons): the digits with RPT before them and CLEAR and BREAK after; CTRL and the
  // up arrow before Q, with @ and the left and right arrows after P; the down arrow before A, with ; : and a wide
  // RETURN after L; the two SHIFTs round Z to /; MOD SEL beside the space bar; and F1-F4 in a column of their own
  // at the right. The photographs are too small to read the keys at the ends of the rows, so which of RPT, CTRL,
  // CLEAR and BREAK sits where is inferred (docs/cgenie.md, Open items).
  std::vector<KeyboardRow> rows;
  rows.push_back({{word("Key Rpt", "RPT"), key("Key 1", "1", "!"), key("Key 2", "2", "\""), key("Key 3", "3", "#"),
                   key("Key 4", "4", "$"), key("Key 5", "5", "%"), key("Key 6", "6", "&"), key("Key 7", "7", "'"),
                   key("Key 8", "8", "("), key("Key 9", "9", ")"), key("Key 0", "0"), key("Key Minus", "-", "="),
                   word("Key Clear", "CLEAR"), word("Key Break", "BREAK"), gap(1.5f), word("Key F1", "F1", 1.25f)},
                  0.0f});
  rows.push_back({{word("Key Ctrl", "CTRL"), arrow("Key Up", up), key("Key Q", "Q"), key("Key W", "W"),
                   key("Key E", "E"), key("Key R", "R"), key("Key T", "T"), key("Key Y", "Y"), key("Key U", "U"),
                   key("Key I", "I"), key("Key O", "O"), key("Key P", "P"), key("Key @", "@", "`"),
                   arrow("Key Left", left), arrow("Key Right", right), gap(0.5f), word("Key F2", "F2", 1.25f)},
                  0.0f});
  rows.push_back({{arrow("Key Down", down), key("Key A", "A"), key("Key S", "S"), key("Key D", "D"),
                   key("Key F", "F"), key("Key G", "G"), key("Key H", "H"), key("Key J", "J"), key("Key K", "K"),
                   key("Key L", "L"), key("Key Semicolon", ";", "+"), key("Key Colon", ":", "*"),
                   word("Key Return", "RETURN", 2.0f), gap(0.5f), word("Key F3", "F3", 1.25f)},
                  1.0f});
  rows.push_back({{word("Key Shift", "SHIFT", 1.75f), key("Key Z", "Z"), key("Key X", "X"), key("Key C", "C"),
                   key("Key V", "V"), key("Key B", "B"), key("Key N", "N"), key("Key M", "M"),
                   key("Key Comma", ",", "<"), key("Key Period", ".", ">"), key("Key Slash", "/", "?"),
                   word("Key Shift", "SHIFT", 1.75f), gap(1.5f), word("Key F4", "F4", 1.25f)},
                  0.5f});
  rows.push_back({{word("Key Mod Sel", "MOD SEL", 1.25f), word("Key Space", "", 9.0f)}, 1.5f});
  return rows;
}

} // namespace vitrine::cores::cgenie

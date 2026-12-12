// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Electron's keyboard: the matrix (fourteen columns on the address lines A0-A13, four rows on the data lines,
// as the Advanced User Guide and MAME's electron.cpp give it) and the UK keyboard's layout and legends.

#include "cores/electron/keyboard.h"

#include <array>
#include <string>
#include <utility>

namespace vitrine::cores::electron {

namespace {

constexpr auto kKeys = std::to_array<Key>({
    {"Key ESCAPE", 13, 0}, {"Key 1", 12, 0}, {"Key 2", 11, 0}, {"Key 3", 10, 0}, {"Key 4", 9, 0},
    {"Key 5", 8, 0},       {"Key 6", 7, 0},  {"Key 7", 6, 0},  {"Key 8", 5, 0},  {"Key 9", 4, 0},
    {"Key 0", 3, 0},       {"Key Minus", 2, 0}, {"Key Left", 1, 0}, {"Key Right", 0, 0}, {"Key BREAK", -1, 0},
    {"Key CAPS LK", 13, 1}, {"Key Q", 12, 1}, {"Key W", 11, 1}, {"Key E", 10, 1}, {"Key R", 9, 1},
    {"Key T", 8, 1},       {"Key Y", 7, 1},  {"Key U", 6, 1},  {"Key I", 5, 1},  {"Key O", 4, 1},
    {"Key P", 3, 1},       {"Key Up", 2, 1}, {"Key Down", 1, 1}, {"Key COPY", 0, 1},
    {"Key CTRL", 13, 2},   {"Key A", 12, 2}, {"Key S", 11, 2}, {"Key D", 10, 2}, {"Key F", 9, 2},
    {"Key G", 8, 2},       {"Key H", 7, 2},  {"Key J", 6, 2},  {"Key K", 5, 2},  {"Key L", 4, 2},
    {"Key SemiColon", 3, 2}, {"Key Colon", 2, 2}, {"Key RETURN", 1, 2},
    {"Key SHIFT", 13, 3},  {"Key Z", 12, 3}, {"Key X", 11, 3}, {"Key C", 10, 3}, {"Key V", 9, 3},
    {"Key B", 8, 3},       {"Key N", 7, 3},  {"Key M", 6, 3},  {"Key Comma", 5, 3}, {"Key Period", 4, 3},
    {"Key Slash", 3, 3},   {"Key DELETE", 1, 3}, {"Key SPACE", 0, 3},
});

using emu::KeyCap;
using emu::KeyLegend;
using emu::KeyboardRow;
using Place = KeyLegend::Place;

// A key: its main legend, the shifted one above it, and the FUNC keyword printed small at its foot.
KeyCap key(std::string control, std::string main, std::string above = {}, std::string func = {},
           float width = 1.0f) {
  KeyCap k;
  k.control = "Key " + std::move(control);
  k.label = main;
  k.width = width;
  if (!above.empty()) {
    k.legends.push_back({Place::Top, std::move(above)});
  }
  k.legends.push_back({Place::Main, std::move(main)});
  if (!func.empty()) {
    k.legends.push_back({Place::BottomRight, std::move(func)});
  }
  return k;
}

// a key with a word on it (ESCAPE, SHIFT): the word small and centred
KeyCap word(std::string control, std::string text, float width, bool sticky = false) {
  auto k = key(std::move(control), std::move(text), {}, {}, width);
  k.modifier = true;
  k.sticky = sticky;
  return k;
}

} // namespace

std::span<const Key> keys() { return kKeys; }

std::vector<KeyboardRow> keyboard_rows() {
  // The Electron's keys, as the UK machine has them: each with its shifted symbol above and the BASIC keyword its
  // FUNC combination types at its foot (the OS's table), and the function key each digit is with FUNC. Arrows and the pound
  // sign are UTF-8.
  const auto digit = [](const char* d, const char* sym, const char* fn) {
    auto k = key(d, d, sym, fn);
    return k;
  };
  return {
      {{word("ESCAPE", "ESCAPE", 1.0f), digit("1", "!", "f1"), digit("2", "\"", "f2"), digit("3", "#", "f3"),
        digit("4", "$", "f4"), digit("5", "%", "f5"), digit("6", "&", "f6"), digit("7", "'", "f7"),
        digit("8", "(", "f8"), digit("9", ")", "f9"), digit("0", "@", "f0"), key("Minus", "-", "="),
        key("Left", "\xE2\x86\x90", "^ ~"), key("Right", "\xE2\x86\x92", "| \\"), word("BREAK", "BREAK", 1.0f)},
       0.0f},
      {{word("CAPS LK", "FUNC", 1.5f, true), key("Q", "Q", {}, "LOCAL"), key("W", "W", {}, "RESTORE"),
        key("E", "E", {}, "ELSE"), key("R", "R", {}, "RUN"), key("T", "T", {}, "THEN"),
        key("Y", "Y", {}, "REPEAT"), key("U", "U", {}, "UNTIL"), key("I", "I", {}, "INPUT"),
        key("O", "O", {}, "OLD"), key("P", "P", {}, "PLOT"), key("Up", "\xE2\x86\x91", "\xC2\xA3 {"),
        key("Down", "\xE2\x86\x93", "_ }"), word("COPY", "COPY", 1.0f)},
       0.0f},
      {{word("CTRL", "CTRL", 1.75f, true), key("A", "A", {}, "AUTO"), key("S", "S", {}, "STEP"),
        key("D", "D", {}, "DRAW"), key("F", "F", {}, "FOR"), key("G", "G", {}, "GOTO"), key("H", "H", {}, "DEG"),
        key("J", "J", {}, "RAD"), key("K", "K", {}, "CHAIN"), key("L", "L", {}, "LIST"),
        key("SemiColon", ";", "+"), key("Colon", ":", "*"), word("RETURN", "RETURN", 1.75f)},
       0.0f},
      {{word("SHIFT", "SHIFT", 2.25f, true), key("Z", "Z", {}, "END"), key("X", "X", {}, "PROC"),
        key("C", "C", {}, "COLOUR"), key("V", "V", {}, "VDU"), key("B", "B", {}, "RENUMBER"), key("N", "N", {}, "NEXT"),
        key("M", "M", {}, "MODE"), key("Comma", ",", "<"), key("Period", ".", ">"),
        key("Slash", "/", "?"), word("SHIFT", "SHIFT", 1.25f, true), word("DELETE", "DELETE", 1.0f)},
       0.0f},
      {{key("SPACE", "", {}, {}, 8.0f)}, 3.25f},
  };
}

} // namespace vitrine::cores::electron

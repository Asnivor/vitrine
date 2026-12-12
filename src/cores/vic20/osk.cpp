// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The layout and legends of the VIC-20's keyboard (the C64's came from it, key for key, so this is the C64 core's
// layout): four rows of 16 standard keys and the space bar, and the column of function keys at the right, each
// f-key with its shifted twin above it. The controls are the names in keyboard.h.

#include "cores/vic20/osk.h"

#include <string>
#include <utility>

namespace vitrine::cores::vic20 {

namespace {

using emu::KeyCap;
using emu::KeyboardRow;
using emu::KeyLegend;
using Place = KeyLegend::Place;

constexpr float kGap = 0.5f;  // between the main block and the function keys

KeyCap key(std::string control, std::string main, std::string above = {}, std::string colour = {},
           float width = 1.0f) {
  KeyCap k;
  k.control = "Key " + std::move(control);
  k.label = main;
  k.width = width;
  if (!above.empty()) {
    k.legends.push_back({Place::Top, std::move(above)});
  }
  k.legends.push_back({Place::Main, std::move(main)});
  if (!colour.empty()) {
    k.legends.push_back({Place::TopRight, std::move(colour)});
  }
  return k;
}

KeyCap word(std::string control, std::string text, float width, bool sticky = false) {
  auto k = key(std::move(control), std::move(text), {}, {}, width);
  k.modifier = true;
  k.sticky = sticky;
  return k;
}

KeyCap fkey(int n) {
  auto k = key("F" + std::to_string(n), "f" + std::to_string(n), "f" + std::to_string(n + 1));
  k.accent = true;
  return k;
}

KeyCap gap(float width = kGap) {
  KeyCap k;
  k.width = width;
  return k;
}

} // namespace

std::vector<KeyboardRow> keyboard_rows() {
  // \xC2\xA3 pound, \xE2\x86\x90 left arrow, \xE2\x86\x91 up arrow, \xCF\x80 pi
  return {
      {{key("Left Arrow", "\xE2\x86\x90"), key("1", "1", "!", "BLK"), key("2", "2", "\"", "WHT"),
        key("3", "3", "#", "RED"), key("4", "4", "$", "CYN"), key("5", "5", "%", "PUR"), key("6", "6", "&", "GRN"),
        key("7", "7", "'", "BLU"), key("8", "8", "(", "YEL"), key("9", "9", ")", "RVS ON"),
        key("0", "0", {}, "RVS OFF"), key("Plus", "+"), key("Minus", "-"), key("Pound", "\xC2\xA3"),
        word("Clear/Home", "CLR HOME", 1.0f), word("Insert/Delete", "INST DEL", 1.0f), gap(), fkey(1)},
       0.0f},
      {{word("Control", "CTRL", 1.5f, true), key("Q", "Q"), key("W", "W"), key("E", "E"), key("R", "R"),
        key("T", "T"), key("Y", "Y"), key("U", "U"), key("I", "I"), key("O", "O"), key("P", "P"), key("At", "@"),
        key("Asterisk", "*"), key("Up Arrow", "\xE2\x86\x91", "\xCF\x80"), word("Restore", "RESTORE", 1.5f), gap(),
        fkey(3)},
       0.0f},
      {{word("Run/Stop", "RUN STOP", 1.0f), word("Lck", "SHIFT LOCK", 1.0f), key("A", "A"), key("S", "S"),
        key("D", "D"), key("F", "F"), key("G", "G"), key("H", "H"), key("J", "J"), key("K", "K"), key("L", "L"),
        key("Colon", ":", "["), key("Semicolon", ";", "]"), key("Equal", "="), word("Return", "RETURN", 2.0f), gap(),
        fkey(5)},
       0.0f},
      {{word("Commodore", "C=", 1.0f, true), word("Left Shift", "SHIFT", 1.5f, true), key("Z", "Z"), key("X", "X"),
        key("C", "C"), key("V", "V"), key("B", "B"), key("N", "N"), key("M", "M"), key("Comma", ",", "<"),
        key("Period", ".", ">"), key("Slash", "/", "?"), word("Right Shift", "SHIFT", 1.5f, true),
        word("Cursor Up/Down", "CRSR \xE2\x86\x91\xE2\x86\x93", 1.0f),
        word("Cursor Left/Right", "CRSR \xE2\x86\x90\xE2\x86\x92", 1.0f), gap(), fkey(7)},
       0.0f},
      {{key("Space", "", {}, {}, 9.0f)}, 3.0f},
  };
}

} // namespace vitrine::cores::vic20

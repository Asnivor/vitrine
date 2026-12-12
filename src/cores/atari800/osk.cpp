// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The layout and legends of the Atari's keyboard: five rows (the 400's membrane and the 800's and XL/XE's keys
// share it), and the console keys in a column at the right.

#include "cores/atari800/osk.h"

#include <utility>

namespace vitrine::cores::atari800 {

namespace {

using emu::KeyCap;
using emu::KeyboardRow;
using emu::KeyLegend;
using Place = KeyLegend::Place;

KeyCap key(std::string control, std::string main, std::string above = {}, float width = 1.0f) {
  KeyCap k;
  k.control = "Key " + std::move(control);
  k.label = main;
  k.width = width;
  if (!above.empty()) {
    k.alt = above;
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

KeyCap console(std::string control, std::string text) {
  KeyCap k;
  k.control = std::move(control);
  k.label = text;
  k.width = 1.5f;
  k.accent = true;
  k.legends.push_back({Place::Main, std::move(text)});
  return k;
}

KeyCap gap(float width) {
  KeyCap k;
  k.width = width;
  return k;
}

}  // namespace

std::vector<KeyboardRow> keyboard_rows(Model model) {
  const bool xl = is_xl(model);
  std::vector<KeyboardRow> rows(5);
  rows[0].keys = {word("Esc", "ESC", 1.0f),
                  key("1", "1", "!"),
                  key("2", "2", "\""),
                  key("3", "3", "#"),
                  key("4", "4", "$"),
                  key("5", "5", "%"),
                  key("6", "6", "&"),
                  key("7", "7", "'"),
                  key("8", "8", "@"),
                  key("9", "9", "("),
                  key("0", "0", ")"),
                  key("<", "<", "CLEAR"),
                  key(">", ">", "INSERT"),
                  word("Delete", "DELETE", 1.5f),
                  word("Break", "BREAK", 1.5f)};
  rows[1].keys = {word("Tab", "TAB", 1.5f),
                  key("Q", "Q"), key("W", "W"), key("E", "E"), key("R", "R"), key("T", "T"), key("Y", "Y"),
                  key("U", "U"), key("I", "I"), key("O", "O"), key("P", "P"),
                  key("-", "-", "_ \xE2\x86\x91"),
                  key("=", "=", "| \xE2\x86\x93"),
                  word("Return", "RETURN", 2.0f)};
  rows[2].keys = {word("Control", "CONTROL", 1.75f, true),
                  key("A", "A"), key("S", "S"), key("D", "D"), key("F", "F"), key("G", "G"), key("H", "H"),
                  key("J", "J"), key("K", "K"), key("L", "L"),
                  key(";", ";", ":"),
                  key("+", "+", "\\ \xE2\x86\x90"),
                  key("*", "*", "^ \xE2\x86\x92"),
                  word("Caps", xl ? "CAPS" : "CAPS LOWR", 1.75f)};
  rows[3].keys = {word("Shift", "SHIFT", 2.25f, true),
                  key("Z", "Z"), key("X", "X"), key("C", "C"), key("V", "V"), key("B", "B"), key("N", "N"),
                  key("M", "M"),
                  key(",", ",", "["),
                  key(".", ".", "]"),
                  key("/", "/", "?"),
                  word("Shift", "SHIFT", 2.0f, true),
                  word("Atari", xl ? "\xE2\x97\x90" : "ATARI", 1.25f)};
  rows[4].indent = 3.0f;
  rows[4].keys = {key("Space", "", {}, 9.0f)};
  // the console keys, at the right of the rows
  const std::vector<KeyCap> consoles = {console("Start", "START"), console("Select", "SELECT"),
                                        console("Option", "OPTION"), console("Reset", "RESET")};
  for (std::size_t r = 0; r < 4; ++r) {
    rows[r].keys.push_back(gap(0.5f));
    rows[r].keys.push_back(consoles[r]);
  }
  if (xl) {
    rows[4].keys.push_back(gap(3.25f));
    rows[4].keys.push_back(console("Key Help", "HELP"));
  }
  if (model == Model::A1200XL) {
    KeyboardRow f;
    for (int i = 1; i <= 4; ++i) {
      auto k = word("F" + std::to_string(i), "F" + std::to_string(i), 1.5f);
      k.accent = true;
      f.keys.push_back(k);
    }
    rows.insert(rows.begin(), f);
  }
  return rows;
}

std::string keyboard_shape(Model model) {
  switch (model) {
    case Model::A400: return "atari400";
    case Model::A800: return "atari800";
    case Model::A1200XL: return "atari1200xl";
    case Model::A600XL:
    case Model::A800XL: return "atarixl";
    default: return "atarixe";
  }
}

}  // namespace vitrine::cores::atari800

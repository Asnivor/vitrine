// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Oric's keyboard: the matrix (from the Oric's circuit as MAME's oric.cpp gives it, row by row) and the
// Oric-1's and Atmos's layouts with their legends.

#include "cores/oric/keyboard.h"

#include <array>
#include <utility>

namespace vitrine::cores::oric {

namespace {

// (row << 3) | column, the column as the AY port A bit
constexpr int k(int row, int column) { return (row << 3) | column; }

constexpr std::array<Key, 58> kKeys = {{
    {"Key ESC", k(1, 5)},        {"Key 1", k(0, 5)},          {"Key 2", k(2, 6)},           {"Key 3", k(0, 7)},
    {"Key 4", k(2, 3)},          {"Key 5", k(0, 2)},          {"Key 6", k(2, 1)},           {"Key 7", k(0, 0)},
    {"Key 8", k(7, 0)},          {"Key 9", k(3, 1)},          {"Key 0", k(7, 2)},           {"Key Minus", k(3, 3)},
    {"Key Equals", k(7, 7)},     {"Key Backslash", k(3, 6)},  {"Key DEL", k(5, 5)},
    {"Key CTRL", k(2, 4)},       {"Key Q", k(1, 6)},          {"Key W", k(6, 7)},           {"Key E", k(6, 3)},
    {"Key R", k(1, 2)},          {"Key T", k(1, 1)},          {"Key Y", k(6, 0)},           {"Key U", k(5, 0)},
    {"Key I", k(5, 1)},          {"Key O", k(5, 2)},          {"Key P", k(5, 3)},           {"Key LeftBracket", k(5, 7)},
    {"Key RightBracket", k(5, 6)}, {"Key RETURN", k(7, 5)},
    {"Key A", k(6, 5)},          {"Key S", k(6, 6)},          {"Key D", k(1, 7)},           {"Key F", k(1, 3)},
    {"Key G", k(6, 2)},          {"Key H", k(6, 1)},          {"Key J", k(1, 0)},           {"Key K", k(3, 0)},
    {"Key L", k(7, 1)},          {"Key SemiColon", k(3, 2)},  {"Key Quote", k(3, 7)},
    {"Key Left SHIFT", k(4, 4)}, {"Key Z", k(2, 5)},          {"Key X", k(0, 6)},           {"Key C", k(2, 7)},
    {"Key V", k(0, 3)},          {"Key B", k(2, 2)},          {"Key N", k(0, 1)},           {"Key M", k(2, 0)},
    {"Key Comma", k(4, 1)},      {"Key Period", k(4, 2)},     {"Key Slash", k(7, 3)},       {"Key Right SHIFT", k(7, 4)},
    {"Key Left", k(4, 5)},       {"Key Right", k(4, 7)},      {"Key Up", k(4, 3)},          {"Key Down", k(4, 6)},
    {"Key SPACE", k(4, 0)},      {"Key FUNCT", k(5, 4), true},
}};

using emu::KeyCap;
using emu::KeyLegend;
using emu::KeyboardRow;
using Place = KeyLegend::Place;

KeyCap key(std::string control, std::string main, std::string shifted = {}, float width = 1.0f) {
  KeyCap c;
  c.control = "Key " + std::move(control);
  c.label = main;
  c.alt = shifted;
  c.width = width;
  if (!shifted.empty()) {
    c.legends.push_back({Place::Top, std::move(shifted)});
  }
  c.legends.push_back({Place::Main, std::move(main)});
  return c;
}

// a key with a word on it, in the keyboard's second colour
KeyCap word(std::string control, std::string text, float width, bool sticky = false) {
  auto c = key(std::move(control), std::move(text), {}, width);
  c.modifier = true;
  c.sticky = sticky;
  return c;
}

} // namespace

std::span<const Key> keys() { return kKeys; }

std::vector<KeyboardRow> keyboard_rows(const std::string& shape) {
  const bool atmos = shape == "atmos";
  // the Atmos's red keys (ESC, CTRL, the SHIFTs, DEL, RETURN, the arrows, FUNCT) in the third colour; the
  // Oric-1's keys are all alike
  const auto special = [&](std::string control, std::string text, float width, bool sticky = false) {
    auto c = word(std::move(control), std::move(text), width, sticky);
    c.modifier = !atmos;
    c.accent = atmos;
    return c;
  };
  // \xC2\xA3 pound; the arrows as printed (from photographs of both machines)
  std::vector<KeyboardRow> rows = {
      {{key("1", "1", "!"), key("2", "2", "@"), key("3", "3", "#"), key("4", "4", "$"), key("5", "5", "%"),
        key("6", "6", "^"), key("7", "7", "&"), key("8", "8", "*"), key("9", "9", "("), key("0", "0", ")"),
        key("Minus", "-", "\xC2\xA3"), key("Equals", "=", "+"), key("Backslash", "\\", "|")},
       1.0f},
      {{special("ESC", "ESC", 1.0f), key("Q", "Q"), key("W", "W"), key("E", "E"), key("R", "R"), key("T", "T"),
        key("Y", "Y"), key("U", "U"), key("I", "I"), key("O", "O"), key("P", "P"), key("LeftBracket", "[", "{"),
        key("RightBracket", "]", "}"), special("DEL", "DEL", 1.0f)},
       0.5f},
      {{special("CTRL", "CTRL", 1.0f, true), key("A", "A"), key("S", "S"), key("D", "D"), key("F", "F"),
        key("G", "G"), key("H", "H"), key("J", "J"), key("K", "K"), key("L", "L"), key("SemiColon", ";", ":"),
        key("Quote", "'", "\""), special("RETURN", "RETURN", 1.5f)},
       0.75f},
      {{special("Left SHIFT", "SHIFT", 1.5f, true), key("Z", "Z"), key("X", "X"), key("C", "C"), key("V", "V"),
        key("B", "B"), key("N", "N"), key("M", "M"), key("Comma", ",", "<"), key("Period", ".", ">"),
        key("Slash", "/", "?"), special("Right SHIFT", "SHIFT", 1.5f, true)},
       0.75f},
      {{special("Left", "\xE2\x86\x90", 1.0f), special("Down", "\xE2\x86\x93", 1.0f), key("SPACE", "", {}, 7.0f),
        special("Up", "\xE2\x86\x91", 1.0f), special("Right", "\xE2\x86\x92", 1.0f)},
       1.0f},
  };
  if (atmos) {
    rows[4].keys.push_back(special("FUNCT", "FUNCT", 1.0f, true));
  }
  return rows;
}

} // namespace vitrine::cores::oric

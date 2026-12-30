// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder, Phill Harvey-Smith
// Derived from: MAME @ db241df3f0 src/mame/sinclair/ql.cpp (the key matrix and the national legends)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/ql/keyboard.h"

#include <format>

namespace vitrine::cores::ql {
namespace {

struct Key {
  int contact; // eight times the column (P1's bit) plus the row (the data bus's bit)
  int row;     // on the case, from the top
  const char* name;
  const char* shifted;
  const char* host;
  float width;
};

constexpr int contact(int column, int row) { return column * 8 + row; }

constexpr int kRows = 5;
constexpr int kShift = contact(7, 0);

// As the keys sit on the case, F1-F5 down the left. SHIFT is one contact under two keys.
constexpr Key kKeys[] = {
    {contact(0, 1), 0, "F1", "", "Keypad 1", 1},
    {contact(1, 3), 0, "ESC", "\u00a9", "Escape", 1},
    {contact(4, 3), 0, "1", "!", "1", 1},
    {contact(6, 1), 0, "2", "@", "2", 1},
    {contact(4, 1), 0, "3", "#", "3", 1},
    {contact(0, 6), 0, "4", "$", "4", 1},
    {contact(0, 2), 0, "5", "%", "5", 1},
    {contact(6, 2), 0, "6", "^", "6", 1},
    {contact(0, 7), 0, "7", "&", "7", 1},
    {contact(6, 0), 0, "8", "*", "8", 1},
    {contact(5, 0), 0, "9", "(", "9", 1},
    {contact(6, 5), 0, "0", ")", "0", 1},
    {contact(5, 5), 0, "-", "_", "-", 1},
    {contact(3, 5), 0, "=", "+", "=", 1},
    {contact(2, 5), 0, "\u00a3", "~", "`", 1},
    {contact(1, 5), 0, "\\", "|", "\\", 1},
    {contact(0, 3), 1, "F2", "", "Keypad 2", 1},
    {contact(5, 3), 1, "TABULATE", "", "Tab", 1.5f},
    {contact(6, 3), 1, "Q", "", "Q", 1},
    {contact(5, 1), 1, "W", "", "W", 1},
    {contact(6, 4), 1, "E", "", "E", 1},
    {contact(5, 4), 1, "R", "", "R", 1},
    {contact(6, 6), 1, "T", "", "T", 1},
    {contact(5, 6), 1, "Y", "", "Y", 1},
    {contact(6, 7), 1, "U", "", "U", 1},
    {contact(5, 2), 1, "I", "", "I", 1},
    {contact(5, 7), 1, "O", "", "O", 1},
    {contact(4, 5), 1, "P", "", "P", 1},
    {contact(3, 0), 1, "[", "{", "[", 1},
    {contact(2, 0), 1, "]", "}", "]", 1},
    {contact(0, 4), 2, "F3", "", "Keypad 3", 1},
    {contact(3, 1), 2, "CAPS LOCK", "", "CapsLock", 1.75f},
    {contact(4, 4), 2, "A", "", "A", 1},
    {contact(3, 3), 2, "S", "", "S", 1},
    {contact(4, 6), 2, "D", "", "D", 1},
    {contact(3, 4), 2, "F", "", "F", 1},
    {contact(3, 6), 2, "G", "", "G", 1},
    {contact(4, 2), 2, "H", "", "H", 1},
    {contact(4, 7), 2, "J", "", "J", 1},
    {contact(3, 2), 2, "K", "", "K", 1},
    {contact(4, 0), 2, "L", "", "L", 1},
    {contact(3, 7), 2, ";", ":", ";", 1},
    {contact(2, 7), 2, "'", "\"", "'", 1},
    {contact(1, 0), 2, "ENTER", "", "Return", 1.75f},
    {contact(0, 0), 3, "F4", "", "Keypad 4", 1},
    {kShift, 3, "SHIFT", "", "Left Shift, Right Shift", 2.25f},
    {contact(2, 1), 3, "Z", "", "Z", 1},
    {contact(7, 3), 3, "X", "", "X", 1},
    {contact(2, 3), 3, "C", "", "C", 1},
    {contact(7, 4), 3, "V", "", "V", 1},
    {contact(2, 4), 3, "B", "", "B", 1},
    {contact(7, 6), 3, "N", "", "N", 1},
    {contact(2, 6), 3, "M", "", "M", 1},
    {contact(7, 7), 3, ",", "<", ",", 1},
    {contact(2, 2), 3, ".", ">", ".", 1},
    {contact(7, 5), 3, "/", "?", "/", 1},
    {contact(0, 5), 4, "F5", "", "Keypad 5", 1},
    {contact(7, 1), 4, "CTRL", "", "Left Ctrl, Right Ctrl", 1.75f},
    {contact(1, 1), 4, "Left", "", "Left", 1},
    {contact(1, 4), 4, "Right", "", "Right", 1},
    {contact(1, 6), 4, "SPACE", "", "Space", 7},
    {contact(1, 2), 4, "Up", "", "Up", 1},
    {contact(1, 7), 4, "Down", "", "Down", 1},
    {contact(7, 2), 4, "ALT", "", "Left Alt, Right Alt", 1.75f},
};

struct Legend {
  int contact;
  const char* main;
  const char* shifted;
};

constexpr Legend kGerman[] = {
    {contact(0, 7), "7", "/"},           {contact(1, 5), "<", ">"},  {contact(2, 0), "+", "*"},
    {contact(2, 1), "Y", ""},            {contact(2, 2), ".", ":"},  {contact(2, 5), "\\", "^"},
    {contact(2, 7), "\u00c4", ""},       {contact(3, 0), "\u00dc", ""}, {contact(3, 5), "#", "'"},
    {contact(3, 7), "\u00d6", ""},       {contact(4, 1), "3", "\u00a3"}, {contact(5, 0), "9", ")"},
    {contact(5, 5), "\u00df", "?"},      {contact(5, 6), "Z", ""},   {contact(6, 0), "8", "("},
    {contact(6, 1), "2", "\""},          {contact(6, 2), "6", "&"},  {contact(6, 5), "0", "="},
    {contact(7, 5), "-", "_"},           {contact(7, 7), ",", ";"},
};

constexpr Legend kSpanish[] = {
    {contact(1, 5), "]", "\u00dc"},  {contact(2, 0), "`", "^"},       {contact(2, 2), ".", "!"},
    {contact(2, 5), "[", "\u00c7"},  {contact(2, 7), ";", ":"},       {contact(3, 0), "'", "\""},
    {contact(3, 7), "\u00d1", ""},   {contact(4, 3), "1", "\u00a1"},  {contact(6, 1), "2", "\u00bf"},
    {contact(6, 2), "6", "/"},       {contact(7, 5), "<", ">"},       {contact(7, 7), ",", "?"},
};

constexpr Legend kItalian[] = {
    {contact(0, 2), "(", "5"},       {contact(0, 6), "'", "4"},       {contact(0, 7), "\u00e8", "7"},
    {contact(1, 5), "<", ">"},       {contact(2, 0), "$", "&"},       {contact(2, 1), "W", ""},
    {contact(2, 2), ":", "/"},       {contact(2, 5), "*", "\u00a7"},  {contact(2, 6), ",", "?"},
    {contact(2, 7), "\u00f9", "%"},  {contact(3, 0), "\u00ec", "="},  {contact(3, 5), "-", "+"},
    {contact(3, 7), "M", ""},        {contact(4, 1), "\"", "3"},      {contact(4, 3), "#", "1"},
    {contact(5, 0), "\u00e7", "9"},  {contact(5, 1), "Z", ""},        {contact(5, 5), ")", "\\"},
    {contact(6, 0), "^", "8"},       {contact(6, 1), "\u00e9", "2"},  {contact(6, 2), "_", "6"},
    {contact(6, 5), "\u00e0", "0"},  {contact(7, 5), "\u00f2", "!"},  {contact(7, 7), ";", "."},
};

// These three as their ROMs' key tables have them ($B555 on, by column from the eighth).
constexpr Legend kFrench[] = {
    {contact(1, 5), "\u00f9", "\u00a3"},
    {contact(2, 0), "\u00e8", "\u00a7"},
    {contact(2, 1), "W", ""},
    {contact(2, 2), ";", ":"},
    {contact(2, 5), "^", "\u00a8"},
    {contact(2, 6), ",", "<"},
    {contact(2, 7), "\u00e0", "/"},
    {contact(3, 0), "\u00e9", "\\"},
    {contact(3, 7), "M", ""},
    {contact(4, 4), "Q", ""},
    {contact(5, 1), "Z", ""},
    {contact(6, 1), "2", "\""},
    {contact(6, 2), "6", "'"},
    {contact(6, 3), "A", ""},
    {contact(7, 5), "\u00e7", "?"},
    {contact(7, 7), ".", ">"},
};

constexpr Legend kSwedish[] = {
    {contact(0, 7), "7", "/"},     {contact(1, 5), "'", "*"},     {contact(2, 0), "\u00fc", "^"},
    {contact(2, 2), ".", ":"},     {contact(2, 5), "<", ">"},     {contact(2, 7), "\u00c4", ""},
    {contact(3, 0), "\u00c5", ""}, {contact(3, 5), "\u00c9", ""}, {contact(3, 7), "\u00d6", ""},
    {contact(5, 0), "9", ")"},     {contact(5, 5), "+", "?"},     {contact(6, 0), "8", "("},
    {contact(6, 1), "2", "\""},    {contact(6, 2), "6", "&"},     {contact(6, 5), "0", "="},
    {contact(7, 5), "-", "_"},     {contact(7, 7), ",", ";"},
};

constexpr Legend kFinnish[] = {
    {contact(0, 7), "7", "/"},     {contact(1, 3), "ESC", "@"},   {contact(1, 5), "<", ">"},
    {contact(2, 0), "*", "^"},     {contact(2, 2), ".", ":"},     {contact(2, 5), "|", "]"},
    {contact(2, 7), "\u00c4", ""}, {contact(3, 0), "\u00c5", ""}, {contact(3, 5), "'", "["},
    {contact(3, 7), "\u00d6", ""}, {contact(5, 0), "9", ")"},     {contact(5, 5), "+", "?"},
    {contact(6, 0), "8", "("},     {contact(6, 1), "2", "\""},    {contact(6, 2), "6", "&"},
    {contact(6, 5), "0", "="},     {contact(7, 5), "-", "_"},     {contact(7, 7), ",", ";"},
};

std::span<const Legend> national(KeyLegends legends) {
  switch (legends) {
  case KeyLegends::German:
    return kGerman;
  case KeyLegends::Spanish:
    return kSpanish;
  case KeyLegends::Italian:
    return kItalian;
  case KeyLegends::French:
    return kFrench;
  case KeyLegends::Swedish:
    return kSwedish;
  case KeyLegends::Finnish:
    return kFinnish;
  default:
    return {};
  }
}

// CTL1 presses the cursor keys and SPACE, CTL2 the function keys (QL User Guide, Concepts, "joystick").
constexpr const char* kDirections[] = {"Up", "Down", "Left", "Right", "Fire"};
constexpr int kJoystickContacts[] = {contact(1, 2), contact(1, 7), contact(1, 1), contact(1, 4), contact(1, 6),
                                     contact(0, 0), contact(0, 3), contact(0, 1), contact(0, 4), contact(0, 5)};

std::string control(const Key& key) { return std::string("Key ") + key.name; }

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, KeyLegends legends, bool keys)
    : legends_(legends), has_keys_(keys) {
  if (has_keys_) {
    for (const auto& key : kKeys) {
      buttons_[static_cast<std::size_t>(key.contact)] = controller.add_button(control(key), "Keyboard");
    }
  }
  std::size_t index = 0;
  for (const int player : {1, 2}) {
    for (const auto* direction : kDirections) {
      joysticks_[index++] = controller.add_button(std::format("P{} {}", player, direction), "Joystick");
    }
  }
}

void Keyboard::update(const emu::InputFrame& input) {
  matrix_ = {};
  const auto close = [this](int at) { matrix_[static_cast<std::size_t>(at / 8)] |= static_cast<std::uint8_t>(1 << at % 8); };
  for (const auto& key : kKeys) {
    if (has_keys_ && input.pressed(buttons_[static_cast<std::size_t>(key.contact)])) {
      close(key.contact);
    }
  }
  for (std::size_t i = 0; i < joysticks_.size(); ++i) {
    if (input.pressed(joysticks_[i])) {
      close(kJoystickContacts[i]);
    }
  }
}

std::uint8_t Keyboard::scan(std::uint8_t columns) const {
  std::uint8_t rows = 0;
  for (std::size_t column = 0; column < matrix_.size(); ++column) {
    if ((columns >> column & 1) != 0) {
      rows |= matrix_[column];
    }
  }
  return rows;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> result;
  for (const auto& key : kKeys) {
    result[control(key)] = key.host;
  }
  for (const int player : {1, 2}) {
    for (const std::string_view direction : kDirections) {
      result[std::format("P{} {}", player, direction)] =
          direction == "Fire" ? std::format("Pad{} A", player)
                              : std::format("Pad{0} {1}, Pad{0} LStick{1}", player, direction);
    }
  }
  return result;
}

std::vector<emu::KeyboardRow> Keyboard::keyboard_layout() const {
  std::vector<emu::KeyboardRow> rows(kRows);
  const auto add = [&](const Key& key) {
    emu::KeyCap cap{control(key), key.name, key.shifted, key.width};
    for (const auto& legend : national(legends_)) {
      if (legend.contact == key.contact) {
        cap.label = legend.main;
        cap.alt = legend.shifted;
      }
    }
    if (cap.control == "Key Left") {
      cap.label = "\u2190";
    } else if (cap.control == "Key Right") {
      cap.label = "\u2192";
    } else if (cap.control == "Key Up") {
      cap.label = "\u2191";
    } else if (cap.control == "Key Down") {
      cap.label = "\u2193";
    }
    cap.sticky = key.contact == kShift || cap.control == "Key CTRL" || cap.control == "Key ALT";
    auto& keys = rows[static_cast<std::size_t>(key.row)].keys;
    keys.push_back(std::move(cap));
    if (key.name[0] == 'F' && key.name[1] != 0) {
      keys.push_back({.width = 0.4f}); // the function keys stand apart
    }
  };
  for (const auto& key : kKeys) {
    add(key);
  }
  for (const auto& key : kKeys) {
    if (key.contact == kShift) {
      add(key); // the right-hand SHIFT
    }
  }
  return rows;
}

} // namespace vitrine::cores::ql

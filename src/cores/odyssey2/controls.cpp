// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Wilbert Pol, hap (BSD-3-Clause)
// Derived from: MAME @ db241df3f0 src/mame/philips/odyssey2.cpp (the keys' matrix)
// Modifications: Copyright (C) 2026 Vitrine contributors.

#include "cores/odyssey2/controls.h"

#include <span>
#include <utility>

namespace vitrine::cores::odyssey2 {
namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kAccent = MatrixKey::kAccent;

struct Cap {
  const char* control;
  const char* label;
  int line;
  int bit;
  const char* host;
  const char* shifted = "";
  float width = 1.0f;
  std::uint8_t look = kPlain;
};

// Most games ask for a number first, so a gamepad has some.
constexpr const char* kKeyOne = "1, Pad1 Start";
constexpr const char* kKeyTwo = "2, Pad1 Back";
constexpr const char* kKeyEnter = "Return, Pad1 Y";

constexpr std::array<Cap, 15> kFlatDigits = {{{"Key 1", "1", 0, 1, kKeyOne},
                                              {"Key 2", "2", 0, 2, kKeyTwo},
                                              {"Key 3", "3", 0, 3, "3"},
                                              {"Key 4", "4", 0, 4, "4"},
                                              {"Key 5", "5", 0, 5, "5"},
                                              {"Key 6", "6", 0, 6, "6"},
                                              {"Key 7", "7", 0, 7, "7"},
                                              {"Key 8", "8", 1, 0, "8"},
                                              {"Key 9", "9", 1, 1, "9"},
                                              {"Key 0", "0", 0, 0, "0"},
                                              {"Key Plus", "+", 2, 0, "Keypad +"},
                                              {"Key Minus", "-", 5, 0, "-, Keypad -"},
                                              {"Key Times", "×", 5, 1, "Keypad *"},
                                              {"Key Divide", "÷", 5, 2, "Keypad /"},
                                              {"Key Equals", "=", 5, 3, "="}}};
constexpr std::array<Cap, 11> kUpper = {{{"Key Q", "Q", 3, 0, "Q"},
                                         {"Key W", "W", 2, 1, "W"},
                                         {"Key E", "E", 2, 2, "E"},
                                         {"Key R", "R", 2, 3, "R"},
                                         {"Key T", "T", 2, 4, "T"},
                                         {"Key Y", "Y", 5, 4, "Y", "YES"},
                                         {"Key U", "U", 2, 5, "U"},
                                         {"Key I", "I", 2, 6, "I"},
                                         {"Key O", "O", 2, 7, "O"},
                                         {"Key P", "P", 1, 7, "P"},
                                         {"Key Clear", "CLEAR", 5, 6, "Backspace", "", 1.5f, kModifier}}};
constexpr std::array<Cap, 10> kMiddle = {{{"Key A", "A", 4, 0, "A"},
                                          {"Key S", "S", 3, 1, "S"},
                                          {"Key D", "D", 3, 2, "D"},
                                          {"Key F", "F", 3, 3, "F"},
                                          {"Key G", "G", 3, 4, "G"},
                                          {"Key H", "H", 3, 5, "H"},
                                          {"Key J", "J", 3, 6, "J"},
                                          {"Key K", "K", 3, 7, "K"},
                                          {"Key L", "L", 1, 6, "L"},
                                          {"Key Enter", "ENTER", 5, 7, kKeyEnter, "", 1.5f, kModifier}}};
constexpr std::array<Cap, 11> kLower = {{{"Key Z", "Z", 4, 1, "Z"},
                                         {"Key X", "X", 4, 2, "X"},
                                         {"Key C", "C", 4, 3, "C"},
                                         {"Key V", "V", 4, 4, "V"},
                                         {"Key B", "B", 4, 5, "B"},
                                         {"Key N", "N", 5, 5, "N", "NO"},
                                         {"Key M", "M", 4, 6, "M"},
                                         {"Key Period", ".", 4, 7, "."},
                                         {"Key Question", "?", 1, 5, "/"},
                                         {"Key Space", "SPACE", 1, 4, "Space", "", 2.0f},
                                         {kResetKey, "RESET", -1, 0, "Delete", "", 1.5f, kAccent}}};
constexpr std::array<Cap, 12> kPlusKeys = {
    {{"Key Escape", "ESC", 7, 7, "End"},
     {"Key Control", "CNTL", 7, 2, "Left Ctrl", "", 1.0f, kModifier},
     {"Key Shift", "SHIFT", 7, 0, "Left Shift, Right Shift", "", 1.5f, MatrixKey::kShift},
     {"Key Lock", "LOCK", 6, 1, "Caps Lock", "", 1.0f, kModifier},
     {"Key Break", "BREAK", 7, 1, "Pause", "", 1.0f, kModifier},
     {"Key Colon", ":", 6, 2, ";", "*"},
     {"Key Bar", "|", 6, 3, "\\", "@"},
     {"Key Right Bracket", "]", 6, 4, "]", "["},
     {"Key Diaeresis", "¨", 6, 5, "'", "^"},
     {"Key Comma", ",", 6, 6, ",", "/"},
     {"Key Less", "<", 6, 7, "[", ">"},
     {"Key Return", "RET", 6, 0, "Keypad Enter", "", 1.0f, kModifier}}};
constexpr std::array<Cap, 12> kOdyssey3Keys = {
    {{"Key Escape", "ESC", 7, 7, "End"},
     {"Key Control", "CTRL", 7, 2, "Left Ctrl", "", 1.0f, kModifier},
     {"Key Shift", "SHIFT", 7, 0, "Left Shift, Right Shift", "", 1.5f, MatrixKey::kShift},
     {"Key Lock", "LOCK", 6, 1, "Caps Lock", "", 1.0f, kModifier},
     {"Key Break", "BREAK", 7, 1, "Pause", "", 1.0f, kModifier},
     {"Key Semicolon", ";", 6, 3, ";", ":"},
     {"Key Apostrophe", "'", 6, 5, "'", "\""},
     {"Key Left Bracket", "[", 6, 6, "[", "{"},
     {"Key Close Bracket", "]", 6, 0, "]", "}"},
     {"Key Comma", ",", 6, 2, ",", "<"},
     {"Key Hyphen", "-", 6, 4, "Page Down", "_"},
     {"Key Equals Plus", "=", 6, 7, "Page Up", "+"}}};

// What shift makes of the first line of keys.
constexpr std::array<const char*, 15> kPlusShifted = {"!", "\"", "£", "$", "%", "&", "'", "(",
                                                      ")", "#",  "↑", "↓", "↖", "←", "→"};
constexpr std::array<const char*, 15> kOdyssey3Shifted = {"!", "@", "#", "$", "%", "^", "&", "*",
                                                          "(", ")", "",  "",  "",  "",  ""};

MatrixRow row_of(std::span<const Cap> caps, float indent, std::span<const char* const> shifted = {}) {
  MatrixRow row;
  row.indent = indent;
  for (std::size_t index = 0; index < caps.size(); ++index) {
    const Cap& cap = caps[index];
    MatrixKey key;
    key.control = cap.control;
    key.label = cap.label;
    key.shifted = index < shifted.size() ? shifted[index] : cap.shifted;
    key.line = cap.line;
    key.bit = cap.bit;
    key.host = cap.host;
    key.width = cap.width;
    key.look = cap.look;
    row.keys.push_back(key);
  }
  return row;
}

struct Contact {
  const char* name;
  const char* first;
  const char* second;
};
// In the order of the lines.
constexpr std::array<Contact, 5> kContactNames = {
    {{"Up", "Up, Pad1 Up, Pad1 LStickUp", "Keypad 8, Pad2 Up, Pad2 LStickUp"},
     {"Right", "Right, Pad1 Right, Pad1 LStickRight", "Keypad 6, Pad2 Right, Pad2 LStickRight"},
     {"Down", "Down, Pad1 Down, Pad1 LStickDown", "Keypad 2, Pad2 Down, Pad2 LStickDown"},
     {"Left", "Left, Pad1 Left, Pad1 LStickLeft", "Keypad 4, Pad2 Left, Pad2 LStickLeft"},
     {"Fire", "Right Ctrl, Keypad 0, Pad1 A, Pad1 B", "Keypad 5, Pad2 A, Pad2 B"}}};

} // namespace

std::vector<MatrixRow> key_rows(Keys keys) {
  std::vector<MatrixRow> rows;
  if (keys == Keys::Flat) {
    rows.push_back(row_of(kFlatDigits, 0.0f));
  } else {
    rows.push_back(row_of(kFlatDigits, 0.0f, keys == Keys::Plus ? kPlusShifted : kOdyssey3Shifted));
  }
  rows.push_back(row_of(kUpper, 0.5f));
  rows.push_back(row_of(kMiddle, 0.75f));
  rows.push_back(row_of(kLower, 1.25f));
  if (keys == Keys::Plus) {
    rows.push_back(row_of(kPlusKeys, 0.5f));
  } else if (keys == Keys::Odyssey3) {
    rows.push_back(row_of(kOdyssey3Keys, 0.5f));
  }
  return rows;
}

std::map<std::string, std::string> default_controls() {
  auto bindings = MatrixKeyboard::bindings(key_rows(Keys::Plus));
  bindings.merge(MatrixKeyboard::bindings(key_rows(Keys::Odyssey3)));
  for (const Contact& contact : kContactNames) {
    bindings[std::string("P1 ") + contact.name] = contact.first;
    bindings[std::string("P2 ") + contact.name] = contact.second;
  }
  return bindings;
}

Sticks::Sticks(emu::ControllerDefinition& controller) {
  for (std::size_t player = 0; player < kPlayers; ++player) {
    const std::string group = "P" + std::to_string(player + 1);
    for (std::size_t contact = 0; contact < kContacts; ++contact) {
      buttons_[player][contact] = controller.add_button(group + " " + kContactNames[contact].name, group);
    }
  }
}

void Sticks::sample(const emu::InputFrame& input, bool shared) {
  for (std::size_t player = 0; player < kPlayers; ++player) {
    closed_[player] = 0;
    for (std::size_t contact = 0; contact < kContacts; ++contact) {
      if (input.pressed(buttons_[player][contact])) {
        closed_[player] |= static_cast<std::uint8_t>(1u << contact);
      }
    }
  }
  joined_ = joined_ || closed_[1] != 0;
  if (shared && !joined_) {
    closed_[1] = closed_[0];
  }
}

void Sticks::sync_state(emu::StateArchive& archive) {
  archive.section("odyssey2.sticks", 1, [&] {
    archive.sync_array("closed", std::span(closed_));
    archive.sync("joined", joined_);
  });
}

} // namespace vitrine::cores::odyssey2

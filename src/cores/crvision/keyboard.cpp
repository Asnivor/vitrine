// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Wilbert Pol, Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/vtech/crvision.cpp (memory map, PIA wiring and input tables)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/crvision/keyboard.h"

namespace vitrine::cores::crvision {

namespace {

// MAME INPUT_PORTS_START(crvision) and (manager), rearranged in keycap order.
// Each entry gives the console's PA select and PB contacts, then the Laser's PB row and PA contact.
struct Key {
  const char* name;
  int pad;
  int contacts;
  int row;
  int mask;
  const char* shifted = "";
};

constexpr Key kDigits[] = {
    {"1", 0, 0x0C, 2, 0x10},       {"2", 1, 0x30, 1, 0x10, "\""}, {"3", 1, 0x60, 0, 0x10, "#"},
    {"4", 1, 0x28, 3, 0x10, "$"},  {"5", 1, 0x48, 4, 0x10, "%"},  {"6", 1, 0x50, 5, 0x10, "&"},
    {"7", 3, 0x06, 6, 0x10, "'"},  {"8", 3, 0x42, 7, 0x10, "("},  {"9", 3, 0x22, 6, 0x08, ")"},
    {"0", 3, 0x12, 5, 0x08},       {"Colon", 3, 0x0A, 3, 0x08, "*"}};
constexpr Key kTop[] = {
    {"Q", 1, 0x18, 2, 0x20}, {"W", 1, 0x0C, 1, 0x20}, {"E", 1, 0x14, 0, 0x20}, {"R", 1, 0x24, 3, 0x20},
    {"T", 1, 0x44, 4, 0x20}, {"Y", 3, 0x05, 5, 0x20}, {"U", 3, 0x03, 6, 0x20}, {"I", 3, 0x41, 7, 0x20},
    {"O", 3, 0x21, 7, 0x08}, {"P", 3, 0x11, 4, 0x08}};
constexpr Key kHome[] = {
    {"A", 1, 0x11, 1, 0x40}, {"S", 1, 0x21, 0, 0x40}, {"D", 1, 0x41, 3, 0x40}, {"F", 1, 0x03, 4, 0x40},
    {"G", 1, 0x05, 5, 0x40}, {"H", 3, 0x44, 6, 0x40}, {"J", 3, 0x24, 7, 0x40}, {"K", 3, 0x14, 6, 0x04},
    {"L", 3, 0x0C, 5, 0x04}};
constexpr Key kBottom[] = {
    {"Z", 1, 0x0A, 1, 0x80}, {"X", 1, 0x12, 0, 0x80}, {"C", 1, 0x22, 3, 0x80}, {"V", 1, 0x42, 4, 0x80},
    {"B", 1, 0x06, 5, 0x80}, {"N", 3, 0x50, 6, 0x80}, {"M", 3, 0x48, 7, 0x80}};
constexpr Key kReturn{"Return", 3, 0x09, 0, 0x08};
constexpr Key kCtrl{"Ctrl", 0, 0x80, 2, 0x40};
constexpr Key kSemicolon{"Semicolon", 3, 0x18, 1, 0x08, "+"};
constexpr Key kPeriod{"Period", 3, 0x60, 0, 0x04, ">"};
constexpr Key kComma{"Comma", 3, 0x28, 4, 0x04, "<"};

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, bool laser, bool manager) : laser_(laser), rows_(5) {
  std::size_t line = 0;
  const auto add = [&](Key key, std::string label = {}, float width = 1.0f) {
    const std::string control = std::string("Key ") + key.name;
    const auto button = controller.add_button(control, "Keyboard");
    contacts_.push_back({button, laser ? key.row : key.pad, laser ? key.mask : key.contacts});
    auto& caps = rows_[line].keys;
    if (!laser && line < 4 && caps.size() == 6) {
      caps.push_back({"", "", "", 0.5f});
    }
    caps.push_back({control, label.empty() ? key.name : label, key.shifted, width,
                    control == "Key Shift" || control == "Key Ctrl"});
  };
  const auto group = [&](std::span<const Key> keys) {
    for (const auto& key : keys) {
      add(key, std::string_view(key.name) == "Colon" ? ":" : key.name);
    }
  };
  group(kDigits);
  // Laser BASIC $E8A3 and the Manager translation table use different punctuation
  // on the same contacts. In particular Y1 bit 3 produces -/= on the Laser and ;/+ on Manager.
  rows_[0].keys[laser ? 9 : 10].alt = manager ? "=" : "@";
  if (laser) {
    rows_[0].keys[0].alt = "!";
    rows_[0].keys[6].alt = "`";
  }
  if (manager) {
    rows_[0].keys[2].alt = "-";
    add(kSemicolon, ";");
  } else {
    add({"Minus", 3, 0x80, 1, 0x08, "="}, "-");
  }
  ++line;
  if (!laser) {
    add(kCtrl, "CNT'L", 1.4f);
  }
  group(kTop);
  if (laser && !manager) {
    add({"Left", 0, 0, 2, 0x08}, "<-");
  } else if (manager) {
    add({"A Ring", 0, 0, 2, 0x08}, "\xC3\x85");
  }
  add(kReturn, laser ? "RETURN" : "RET'N", 1.7f);
  ++line;
  if (laser) {
    add(kCtrl, "CTRL", 1.4f);
  } else {
    add({"Left", 1, 0x09, 0, 0}, "<-");
  }
  group(kHome);
  if (laser && !manager) {
    add({"Semicolon", 0, 0, 3, 0x04, "+"}, ";");
    add({"Right", 0, 0, 1, 0x04}, "->");
  } else if (manager) {
    add({"O Umlaut", 0, 0, 3, 0x04}, "\xC3\x96");
    add({"A Umlaut", 0, 0, 1, 0x04}, "\xC3\x84");
  } else {
    add(kSemicolon, ";");
    add({"Right", 2, 0x80, 0, 0}, "->");
  }
  ++line;
  add({"Shift", 1, 0x80, 2, 0x80}, "SHIFT", 1.7f);
  group(kBottom);
  add(laser ? kComma : kPeriod, laser ? "," : ".");
  add(laser ? kPeriod : kComma, laser ? "." : ",");
  add({"Slash", 3, 0x30, 2, 0x04, "?"}, "/");
  rows_[line].keys.push_back(rows_[line].keys.front());
  ++line;
  rows_[line].indent = 3;
  add({"Space", 2, 0x0C, 7, 0x04}, "SPACE", 6);
  constexpr const char* kButtons[] = {"Up", "Down", "Left", "Right", "B1", "B2"};
  for (std::size_t port = 0; port < sticks_.size(); ++port) {
    for (std::size_t i = 0; i < sticks_[port].size(); ++i) {
      sticks_[port][i] = controller.add_button("P" + std::to_string(port + 1) + " " + kButtons[i], "Joystick");
    }
  }
}

void Keyboard::poll(const emu::InputFrame& input) {
  keys_.fill(0xFF);
  pads_.fill(0xFF);
  for (const auto& contact : contacts_) {
    if (input.pressed(contact.button)) {
      auto& row = laser_ ? keys_[contact.row] : pads_[contact.row];
      row &= static_cast<std::uint8_t>(~contact.mask);
    }
  }
  for (std::size_t port = 0; port < sticks_.size(); ++port) {
    const auto pressed = [&](int index) { return input.pressed(sticks_[port][index]); };
    const int x = pressed(3) - pressed(2);
    const int y = pressed(1) - pressed(0);
    // The diagonals have their own pads, not simply both cardinal switches (MAME PA0 and PA2).
    constexpr int kDirections[3][3] = {{0x18, 0x08, 0x44}, {0x20, 0, 0x04}, {0x60, 0x02, 0x03}};
    auto& pad = pads_[port * 2];
    pad &= static_cast<std::uint8_t>(~kDirections[y + 1][x + 1]);
    if (pressed(4)) {
      pads_[port * 2 + 1] &= 0x7F;
    }
    if (pressed(5)) {
      pad &= 0x7F;
    }
  }
}

std::uint8_t Keyboard::read(std::uint8_t select, bool keyboard) const {
  const std::span<const std::uint8_t> rows = keyboard ? std::span(keys_.data(), keys_.size())
                                                     : std::span(pads_.data(), pads_.size());
  std::uint8_t result = 0xFF;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    if ((select & (1 << i)) == 0) {
      result &= rows[i];
    }
  }
  return result;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> bindings{
      {"Key Space", "Space"}, {"Key Return", "Return"}, {"Key Shift", "Left Shift, Right Shift"},
      {"Key Ctrl", "Left Ctrl, Right Ctrl"}, {"Key Left", "Backspace"}, {"Key Right", "Tab"},
      {"Key Colon", "'"}, {"Key Semicolon", ";"}, {"Key Minus", "-"}, {"Key Period", "."},
      {"Key Comma", ","}, {"Key Slash", "/"}, {"Key A Ring", "\\"}, {"Key O Umlaut", "["},
      {"Key A Umlaut", "]"}, {"P1 Up", "Up"}, {"P1 Down", "Down"}, {"P1 Left", "Left"},
      {"P1 Right", "Right"}, {"P1 B1", "Left Alt"}, {"P1 B2", "Right Alt"}, {"Reset", "F10"},
      {"P2 Up", "Keypad 8"}, {"P2 Down", "Keypad 2"}, {"P2 Left", "Keypad 4"}, {"P2 Right", "Keypad 6"},
      {"P2 B1", "Keypad 0"}, {"P2 B2", "Keypad ."}};
  for (char key : std::string_view("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")) {
    bindings[std::string("Key ") + key] = std::string(1, key);
  }
  return bindings;
}

} // namespace vitrine::cores::crvision

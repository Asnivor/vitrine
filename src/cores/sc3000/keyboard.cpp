// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0
//               src/devices/bus/sg1000_exp/sk1100.cpp (the SK-1100 keyboard matrix and its keys' legends)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/sc3000/keyboard.h"

namespace vitrine::cores::sc3000 {

namespace {

const KeyDefinition& definition(const char* control) {
  for (const auto& key : kKeys) {
    if (std::string_view(key.control) == control) {
      return key;
    }
  }
  return kKeys[0];
}

emu::KeyLegend legend(emu::KeyLegend::Place place, std::string text) {
  emu::KeyLegend l;
  l.place = place;
  l.text = std::move(text);
  return l;
}

emu::KeyCap key_cap(const char* control, Layout layout, float width = 1.0f, bool modifier = false, bool accent = false,
                    bool sticky = false) {
  const auto& d = definition(control);
  emu::KeyCap k;
  k.control = d.control;
  k.label = d.main;
  k.alt = d.shifted;
  k.width = width;
  k.modifier = modifier;
  k.accent = accent;
  k.sticky = sticky;
  if (std::string_view(d.control) == "Key Kana") {
    k.legends.push_back(legend(emu::KeyLegend::Place::Main, layout == Layout::Japanese ? "KANA" : "ENG/DIER"));
  } else {
    if (std::string_view(d.shifted).size() > 0) {
      k.legends.push_back(legend(emu::KeyLegend::Place::Top, d.shifted));
    }
    k.legends.push_back(legend(emu::KeyLegend::Place::Main, d.main));
  }
  if (std::string_view(d.keyword).size() > 0) {
    k.legends.push_back(legend(emu::KeyLegend::Place::Below, d.keyword));
  }
  return k;
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, Layout layout) : layout_(layout) {
  port_a_.fill(0xFF);
  port_b_.fill(0x0F);
  for (std::size_t i = 0; i < kKeys.size(); ++i) {
    buttons_[i] = static_cast<int>(controller.add_button(kKeys[i].control, "Keyboard"));
  }
}

void Keyboard::sample(const emu::InputFrame& input) {
  port_a_.fill(0xFF);
  port_b_.fill(0x0F);
  for (std::size_t i = 0; i < kKeys.size(); ++i) {
    if (!input.pressed(static_cast<std::size_t>(buttons_[i]))) {
      continue;
    }
    const auto& key = kKeys[i];
    auto& port = key.port_b ? port_b_ : port_a_;
    port[key.row] = static_cast<std::uint8_t>(port[key.row] & ~(1u << key.bit));
  }
}

std::uint8_t Keyboard::port_a(int row) const { return port_a_[static_cast<std::size_t>(row & 7)]; }

std::uint8_t Keyboard::port_b(int row) const { return port_b_[static_cast<std::size_t>(row & 7)]; }

namespace {

// It isn't in the matrix: the core gives it to the CPU as an NMI.
emu::KeyCap reset_cap() {
  emu::KeyCap cap;
  cap.control = "Key Reset";
  cap.label = "RESET";
  cap.modifier = true;
  return cap;
}

} // namespace

std::vector<emu::KeyboardRow> Keyboard::rows(Layout layout) {
  std::vector<emu::KeyboardRow> rows(5);
  rows[0].keys = {key_cap("Key 1", layout),  key_cap("Key 2", layout),  key_cap("Key 3", layout),
                  key_cap("Key 4", layout),  key_cap("Key 5", layout),  key_cap("Key 6", layout),
                  key_cap("Key 7", layout),  key_cap("Key 8", layout),  key_cap("Key 9", layout),
                  key_cap("Key 0", layout),  key_cap("Key Minus", layout), key_cap("Key Caret", layout),
                  key_cap("Key Yen", layout), key_cap("Key Break", layout, 1.0f, true),
                  reset_cap()};
  rows[1].keys = {key_cap("Key Q", layout), key_cap("Key W", layout), key_cap("Key E", layout),
                  key_cap("Key R", layout), key_cap("Key T", layout), key_cap("Key Y", layout),
                  key_cap("Key U", layout), key_cap("Key I", layout), key_cap("Key O", layout),
                  key_cap("Key P", layout), key_cap("Key At", layout), key_cap("Key Left Bracket", layout)};
  rows[2].keys = {key_cap("Key A", layout),         key_cap("Key S", layout),         key_cap("Key D", layout),
                  key_cap("Key F", layout),         key_cap("Key G", layout),         key_cap("Key H", layout),
                  key_cap("Key J", layout),         key_cap("Key K", layout),         key_cap("Key L", layout),
                  key_cap("Key Semicolon", layout), key_cap("Key Colon", layout),     key_cap("Key Right Bracket", layout)};
  rows[3].keys = {key_cap("Key Shift", layout, 1.5f, true, false, true),
                  key_cap("Key Z", layout),
                  key_cap("Key X", layout),
                  key_cap("Key C", layout),
                  key_cap("Key V", layout),
                  key_cap("Key B", layout),
                  key_cap("Key N", layout),
                  key_cap("Key M", layout),
                  key_cap("Key Comma", layout),
                  key_cap("Key Period", layout),
                  key_cap("Key Slash", layout),
                  key_cap("Key Backslash", layout)};
  rows[4].keys = {key_cap("Key Func", layout, 1.0f, true),
                  key_cap("Key Kana", layout, 1.0f, true),
                  key_cap("Key Graph", layout, 1.0f, true),
                  key_cap("Key Ctrl", layout, 1.0f, true, false, true),
                  key_cap("Key Space", layout, 5.0f),
                  key_cap("Key Clr Home", layout),
                  key_cap("Key Del Ins", layout),
                  key_cap("Key Left", layout),
                  key_cap("Key Down", layout),
                  key_cap("Key Up", layout),
                  key_cap("Key Right", layout),
                  key_cap("Key Return", layout, 1.5f, false, true)};
  return rows;
}

std::map<std::string, std::string> Keyboard::default_bindings() {
  std::map<std::string, std::string> b{
      {"Key Return", "Return"},
      {"Key Space", "Space"},
      {"Key Shift", "Left Shift, Right Shift"},
      {"Key Ctrl", "Left Ctrl, Right Ctrl"},
      {"Key Graph", "Left Alt"},
      {"Key Kana", "Right Alt"},
      {"Key Func", "Tab"},
      {"Key Break", "Escape"},
      {"Key Reset", "End"},
      {"Key Clr Home", "Insert, Home"},
      {"Key Del Ins", "Delete"},
      {"Key Minus", "-"},
      {"Key Caret", "="},
      {"Key Comma", ","},
      {"Key Period", "."},
      {"Key Slash", "/"},
      {"Key Semicolon", ";"},
      {"Key Colon", "'"},
      {"Key At", "["},
      {"Key Left Bracket", "]"},
      {"Key Right Bracket", "`"},
      {"Key Backslash", "\\"},
      {"Key Yen", "Backspace"},
      {"Key Up", "Up"},
      {"Key Down", "Down"},
      {"Key Left", "Left"},
      {"Key Right", "Right"},
  };
  for (char c = '0'; c <= '9'; ++c) {
    b[std::string("Key ") + c] = std::string(1, c);
  }
  for (char c = 'A'; c <= 'Z'; ++c) {
    b[std::string("Key ") + c] = std::string(1, c);
  }
  return b;
}

} // namespace vitrine::cores::sc3000

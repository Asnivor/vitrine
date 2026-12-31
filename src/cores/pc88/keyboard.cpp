// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/nec/pc88_kbd.cpp (direct keyboard matrix)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc88/keyboard.h"

#include <sstream>
#include <stdexcept>

namespace vitrine::cores::pc88 {
namespace {
constexpr const char* kRows = "STOP COPY #1 F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 #1 ROLLUP ROLLDOWN\n"
                              "ESC 1 2 3 4 5 6 7 8 9 0 - ^ Yen DEL #1 HOME Up HELP #1 KP7 KP8 KP9 KP-\n"
                              "TAB Q W E R T Y U I O P @ [ RETURN #1 Left Down Right #1 KP4 KP5 KP6 KP+\n"
                              "CTRL A S D F G H J K L ; : ] #6 KP1 KP2 KP3 KP*\n"
                              "SHIFT Z X C V B N M , . / _ RSHIFT #5 KP0 KP, KP. KP/\n"
                              "CAPS GRPH KANA SPACE Henkan Kettei PC Zenkaku #2 KP=";

constexpr int kKana = 69;
constexpr int kCaps = 87;
constexpr int kShift = 70;
constexpr int kRightShift = 127;

int scan_code(const std::string& label) {
  static const std::string_view kMatrix[] = {
      "KP0",  "KP1", "KP2", "KP3",    "KP4",    "KP5",      "KP6",   "KP7", "KP8",    "KP9",    "KP*",   "KP+",
      "KP=",  "KP,", "KP.", "RETURN", "@",      "A",        "B",     "C",   "D",      "E",      "F",     "G",
      "H",    "I",   "J",   "K",      "L",      "M",        "N",     "O",   "P",      "Q",      "R",     "S",
      "T",    "U",   "V",   "W",      "X",      "Y",        "Z",     "[",   "Yen",    "]",      "^",     "-",
      "0",    "1",   "2",   "3",      "4",      "5",        "6",     "7",   "8",      "9",      ":",     ";",
      ",",    ".",   "/",   "_",      "HOME",   "Up",       "Right", "DEL", "GRPH",   "KANA",   "SHIFT", "CTRL",
      "STOP", "F1",  "F2",  "F3",     "F4",     "F5",       "SPACE", "ESC", "TAB",    "Down",   "Left",  "HELP",
      "COPY", "KP-", "KP/", "CAPS",   "ROLLUP", "ROLLDOWN", "",      "",    "",       "",       "",      "",
      "F6",   "F7",  "F8",  "F9",     "F10",    "",         "",      "",    "Henkan", "Kettei", "PC",    "Zenkaku"};
  if (label == "RSHIFT") {
    return kRightShift;
  }
  for (int index = 0; index < static_cast<int>(std::size(kMatrix)); ++index) {
    if (label == kMatrix[index]) {
      return index;
    }
  }
  throw std::logic_error("Unknown NEC keyboard legend.");
}
} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, bool joystick) : joystick_(joystick) {
  buttons_.fill(-1);
  std::istringstream keys(kRows);
  std::string label;
  while (keys >> label) {
    if (!label.starts_with('#')) {
      buttons_[scan_code(label)] = static_cast<int>(controller.add_button("Key " + label, "Keyboard"));
    }
  }
  if (joystick_) {
    const std::string prefix = "P1";
    int index = 0;
    for (const auto* name : {"Up", "Down", "Left", "Right", "Fire 1", "Fire 2"}) {
      stick_buttons_[index++] = controller.add_button(prefix + " " + name, prefix);
    }
  }
}

std::vector<emu::KeyboardRow> Keyboard::layout() const {
  std::vector<emu::KeyboardRow> rows;
  std::istringstream keyboard(kRows);
  std::string line;
  while (std::getline(keyboard, line)) {
    auto& row = rows.emplace_back();
    std::istringstream labels(line);
    std::string label;
    while (labels >> label) {
      auto& key = row.keys.emplace_back();
      if (label.starts_with('#')) {
        key.width = static_cast<float>(label[1] - '0');
        continue;
      }
      key.control = "Key " + label;
      key.label = label.starts_with("KP") ? label.substr(2) : label == "RSHIFT" ? "SHIFT" : label;
      key.modifier =
          label == "CTRL" || label.ends_with("SHIFT") || label == "KANA" || label == "CAPS" || label == "GRPH";
      key.sticky = key.modifier && label != "CAPS" && label != "KANA";
      key.accent = label == "STOP" || (label.size() > 1 && label.starts_with('F'));
      key.width = label == "SPACE"                                ? 7.0f
                  : label == "RETURN" || label.ends_with("SHIFT") ? 2.0f
                  : key.modifier || key.accent                    ? 1.5f
                                                                  : 1.0f;
      if (label.size() == 1 && label.front() >= '1' && label.front() <= '9') {
        key.alt = std::string(1, static_cast<char>(label.front() ^ 0x10));
      } else if (label == "DEL") {
        key.alt = "INS";
      } else if (label == ":") {
        key.alt = "*";
      } else if (label == ";") {
        key.alt = "+";
      }
    }
  }
  return rows;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> bindings{{"Key ROLLUP", "Page Down"},
                                              {"Key ROLLDOWN", "Keypad Enter"},
                                              {"Key KP,", "Numlock"},
                                              {"Key Henkan", "#"},
                                              {"Key Kettei", "NonUSBackslash"},
                                              {"Key PC", "Application"},
                                              {"Key Zenkaku", "Pause"},
                                              {"Key RETURN", "Return"},
                                              {"Key SPACE", "Space"},
                                              {"Key SHIFT", "Left Shift"},
                                              {"Key RSHIFT", "Right Shift"},
                                              {"Key CTRL", "Left Ctrl, Right Ctrl"},
                                              {"Key CAPS", "CapsLock"},
                                              {"Key GRPH", "Left Alt"},
                                              {"Key ESC", "Escape"},
                                              {"Key TAB", "Tab"},
                                              {"Key STOP", "End"},
                                              {"Key KANA", "Right Alt"},
                                              {"Key DEL", "Backspace, Delete"},
                                              {"Key :", "'"},
                                              {"Key ^", "="},
                                              {"Key @", "["},
                                              {"Key [", "]"},
                                              {"Key ]", "\\"},
                                              {"Key Yen", "`"},
                                              {"Key HOME", "Home"},
                                              {"Key COPY", "PrintScreen"},
                                              {"Key HELP", "Insert"},
                                              {"Key _", "PageUp"}};
  for (char label : std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-;.,/")) {
    bindings[std::string("Key ") + label] = std::string(1, label);
  }
  for (const std::string label :
       {"Up", "Down", "Left", "Right", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10"}) {
    bindings["Key " + label] = label;
  }
  for (char label : std::string("0123456789+-*/.=")) {
    bindings[std::string("Key KP") + label] = std::string("Keypad ") + label;
  }
  return bindings;
}

void Keyboard::sample(const emu::InputFrame& input) {
  const auto held = [&](int code) {
    return buttons_[code] >= 0 && input.pressed(static_cast<std::size_t>(buttons_[code]));
  };
  // pc8801mk2sr_state::opn_porta_r and opn_portb_r split the
  // same six active-low pins across the two SSG ports.
  stick_ = 0xFF;
  if (joystick_) {
    for (int bit = 0; bit < 6; ++bit) {
      if (input.pressed(stick_buttons_[bit])) {
        stick_ &= static_cast<std::uint8_t>(~(1 << bit));
      }
    }
  }
  if (held(kCaps) && !caps_held_) {
    caps_ = !caps_;
  }
  if (held(kKana) && !kana_held_) {
    kana_ = !kana_;
  }
  caps_held_ = held(kCaps);
  kana_held_ = held(kKana);
  rows_.fill(0xFF);
  for (int code = 0; code < kRightShift; ++code) {
    const bool down = code == kKana ? kana_ : code == kCaps ? caps_ : held(code);
    if (down || (code == kShift && held(kRightShift))) {
      rows_[code / 8] &= static_cast<std::uint8_t>(~(1 << (code % 8)));
    }
  }
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    archive.sync_array("rows", std::span(rows_));
    archive.sync("stick", stick_);
    archive.sync("caps", caps_);
    archive.sync("kana", kana_);
    archive.sync("caps_held", caps_held_);
    archive.sync("kana_held", kana_held_);
  });
}
} // namespace vitrine::cores::pc88

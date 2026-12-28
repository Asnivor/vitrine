// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/sharp/mz2000.cpp (mz80be and mz80bj key matrices)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/mz80b/keyboard.h"

#include <sstream>

namespace vitrine::cores::mz80b {
namespace {
constexpr const char* kMatrix[] = {
    "F1",   "F2",   "F3",    "F4",    "F5",   "F6",   "F7",    "F8",  "F9",  "F10", "KP8", "KP9",   "KP00", "KP.",
    "KP+",  "KP-",  "KP0",   "KP1",   "KP2",  "KP3",  "KP4",   "KP5", "KP6", "KP7", "TAB", "SPACE", "CR",   "Up",
    "Down", "Left", "Right", "BREAK", "/",    "A",    "B",     "C",   "D",   "E",   "F",   "G",     "H",    "I",
    "J",    "K",    "L",     "M",     "N",    "O",    "P",     "Q",   "R",   "S",   "T",   "U",     "V",    "W",
    "X",    "Y",    "Z",     "^",     "\\",   "?",    ".",     ",",   "0",   "1",   "2",   "3",     "4",    "5",
    "6",    "7",    "8",     "9",     ":",    ";",    "-",     "@",   "[",   "",    "]",   "",      "CLR",  "INST",
    "",     "",     "",      "",      "GRPH", "LOCK", "SHIFT", "RVS", "",    "",    "",    ""};
} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, bool japanese) : japanese_(japanese) {
  for (std::size_t i = 0; i < buttons_.size(); ++i) {
    const std::string label = kMatrix[i];
    const auto key = japanese && label == "RVS" ? "KANA" : label;
    buttons_[i] = label.empty() ? -1 : static_cast<int>(controller.add_button("Key " + key, "Keyboard"));
  }
}

void Keyboard::sample(const emu::InputFrame& input) {
  rows_.fill(0xff);
  for (std::size_t i = 0; i < buttons_.size(); ++i) {
    if (buttons_[i] >= 0 && input.pressed(static_cast<std::size_t>(buttons_[i]))) {
      rows_[i / 8] &= static_cast<std::uint8_t>(~(1 << (i % 8)));
    }
  }
}

std::uint8_t Keyboard::read(int select) const {
  if ((select & 0x10) != 0 && (select & 15) != 15) {
    return rows_[select & 15];
  }
  std::uint8_t result = 0xff;
  for (const auto row : rows_) {
    result &= row;
  }
  return result;
}

std::vector<emu::KeyboardRow> Keyboard::layout() const {
  // MAME's mz80be layout notes place CLR and INST between BREAK and CR.
  constexpr const char* kRows[] = {"F1 F2 F3 F4 F5 F6 F7 F8 F9 F10",
                                   "TAB 1 2 3 4 5 6 7 8 9 0 - ^ \\ BREAK KP7 KP8 KP9 KP-",
                                   "GRPH Q W E R T Y U I O P @ [ CLR INST KP4 KP5 KP6 KP+",
                                   "LOCK A S D F G H J K L ; : ] CR KP1 KP2 KP3",
                                   "SHIFT Z X C V B N M , . / ? SHIFT Up KP0 KP00 KP.",
                                   "RVS SPACE Left Down Right"};
  std::vector<emu::KeyboardRow> result;
  for (const auto* line : kRows) {
    auto& row = result.emplace_back();
    std::istringstream labels(line);
    std::string label;
    while (labels >> label) {
      if (japanese_ && label == "RVS") {
        label = "KANA";
      }
      auto& key = row.keys.emplace_back();
      key.control = "Key " + label;
      key.label = label.starts_with("KP") ? label.substr(2) : label;
      key.sticky = label == "SHIFT" || label == "GRPH";
      key.modifier = key.sticky || label == "LOCK" || label == "KANA" || label == "RVS";
      key.accent = label.starts_with("F") && label.size() > 1;
      key.width = label == "SPACE"                                 ? 9.0f
                  : label == "SHIFT" || label == "CR"              ? 2.0f
                  : key.accent || key.modifier || label == "BREAK" ? 1.5f
                                                                   : 1.0f;
      if (label == ":") {
        key.alt = "*";
      } else if (label == "INST") {
        key.alt = "DEL";
      } else if (label == "CLR") {
        key.alt = "HOME";
      }
    }
  }
  return result;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> keys{{"Key CR", "Return"},
                                          {"Key SPACE", "Space"},
                                          {"Key SHIFT", "Left Shift, Right Shift"},
                                          {"Key TAB", "Tab"},
                                          {"Key BREAK", "Escape"},
                                          {"Key LOCK", "CapsLock"},
                                          {"Key GRPH", "Left Alt"},
                                          {"Key RVS", "Right Alt"},
                                          {"Key KANA", "Right Alt"},
                                          {"Key CLR", "Home"},
                                          {"Key INST", "Backspace, Insert"},
                                          {"Key :", "'"},
                                          {"Key ^", "="},
                                          {"Key @", "["},
                                          {"Key [", "]"},
                                          {"Key ]", "\\"},
                                          {"Key \\", "PageDown"},
                                          {"Key ?", "End"}};
  for (const std::string label : kMatrix) {
    if ((label.size() == 1 || label.starts_with("F") || label == "Up" || label == "Down" || label == "Left" ||
         label == "Right") &&
        !keys.contains("Key " + label)) {
      keys["Key " + label] = label;
    } else if (label.starts_with("KP")) {
      keys["Key " + label] = "Keypad " + label.substr(2);
    }
  }
  return keys;
}
} // namespace vitrine::cores::mz80b

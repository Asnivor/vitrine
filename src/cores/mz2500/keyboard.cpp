// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mz2500/keyboard.h"

#include <bit>
#include <sstream>

namespace vitrine::cores::mz2500 {
namespace {
// MAME mz2500.cpp's KEY0..KEYD rows, each bit 0 to 7. Empty entries are unconnected contacts.
constexpr const char* kMatrix[] = {
    "F1",     "F2",   "F3",   "F4",   "F5",    "F6",    "F7",        "F8",  "F9",       "F10", "KP8",  "KP9",   "KP,",
    "KP.",    "KP+",  "KP-",  "KP0",  "KP1",   "KP2",   "KP3",       "KP4", "KP5",      "KP6", "KP7",  "TAB",   "SPACE",
    "RETURN", "Up",   "Down", "Left", "Right", "BREAK", "/",         "A",   "B",        "C",   "D",    "E",     "F",
    "G",      "H",    "I",    "J",    "K",     "L",     "M",         "N",   "O",        "P",   "Q",    "R",     "S",
    "T",      "U",    "V",    "W",    "X",     "Y",     "Z",         "^",   "\xC2\xA5", "_",   ".",    ",",     "0",
    "1",      "2",    "3",    "4",    "5",     "6",     "7",         "8",   "9",        ":",   ";",    "-",     "@",
    "[",      "",     "]",    "COPY", "CLR",   "INST",  "BACKSPACE", "ESC", "KP*",      "KP/", "GRPH", "SLOCK", "SHIFT",
    "KANA",   "CTRL", "",     "",     "",      "KJ1",   "KJ2",       "",    "",         "",    "",     "",      "",
    "LOGO",   "HELP", "",     "",     "",      "",      "",          ""};
constexpr int kMatrixSize = static_cast<int>(std::size(kMatrix));

// The keyboard as the MZ-2500 lays it out, left to right and top to bottom: the main block, the cursor keys
// and the numeric keypad on the right. Each token is a legend from kMatrix ("" = gap).
constexpr const char* kLayout[] = {"ESC F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 #1 KP7 KP8 KP9 KP/",
                                   "1 2 3 4 5 6 7 8 9 0 - ^ \xC2\xA5 BACKSPACE #1 KP4 KP5 KP6 KP*",
                                   "TAB Q W E R T Y U I O P @ [ ] #1 KP1 KP2 KP3 KP-",
                                   "CTRL A S D F G H J K L ; : RETURN #1 KP0 KP, KP. KP+",
                                   "SLOCK Z X C V B N M , . / _ SHIFT #1 Up",
                                   "GRPH KANA LOGO SPACE KJ1 KJ2 HELP COPY CLR INST #1 Left Down Right BREAK"};

std::string control_for(const std::string& label) { return "Key " + label; }

// The second legend printed on the key (the shifted symbol), as the keyboard shows it.
std::string_view alt_legend(std::string_view label) {
  struct Pair {
    std::string_view label, alt;
  };
  static constexpr Pair kAlts[] = {{"1", "!"}, {"2", "\""}, {"3", "#"}, {"4", "$"},       {"5", "%"},
                                   {"6", "&"}, {"7", "'"},  {"8", "("}, {"9", ")"},       {"-", "="},
                                   {":", "*"}, {";", "+"},  {"@", "`"}, {"[", "{"},       {"]", "}"},
                                   {"/", "?"}, {".", ">"},  {",", "<"}, {"\xC2\xA5", "|"}};
  for (const auto& pair : kAlts) {
    if (label == pair.label) {
      return pair.alt;
    }
  }
  return {};
}

float key_width(std::string_view label) {
  if (label == "SPACE") {
    return 6.0f;
  }
  if (label == "RETURN" || label == "SHIFT" || label == "BACKSPACE") {
    return 2.0f;
  }
  if (label == "TAB" || label == "CTRL" || label == "SLOCK" || label == "GRPH" || label == "KANA" || label == "ESC" ||
      label == "BREAK" || label == "LOGO" || label == "HELP" || label == "COPY" || label == "CLR" || label == "INST") {
    return 1.5f;
  }
  return 1.0f;
}

std::string display_legend(std::string_view label) {
  if (label.starts_with("KP") && label.size() > 2) {
    return std::string(label.substr(2));
  }
  if (label == "SPACE") {
    return "SPACE";
  }
  return std::string(label);
}
} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller) {
  buttons_.fill(-1);
  for (int i = 0; i < kMatrixSize; ++i) {
    if (kMatrix[i][0] != '\0') {
      buttons_[static_cast<std::size_t>(i)] =
          static_cast<int>(controller.add_button(control_for(kMatrix[i]), "Keyboard"));
    }
  }
  rows_.fill(0xff);
}

void Keyboard::sample(const emu::InputFrame& input) {
  rows_.fill(0xff);
  for (int i = 0; i < kMatrixSize; ++i) {
    const int button = buttons_[static_cast<std::size_t>(i)];
    if (button >= 0 && input.pressed(static_cast<std::size_t>(button))) {
      rows_[static_cast<std::size_t>(i / 8)] &= static_cast<std::uint8_t>(~(1 << (i % 8)));
    }
  }
}

std::uint8_t Keyboard::read(int select) const {
  // The PIO's select latch: bit 4 low (or the low nibble all ones) reads every row ANDed together for the
  // any-key status; otherwise the low nibble picks a row (14 and 15 are unconnected).
  if ((select & 0x10) == 0 || (select & 0x0f) == 0x0f) {
    std::uint8_t result = 0xff;
    for (int row = 0; row < kRows; ++row) {
      result &= rows_[static_cast<std::size_t>(row)];
    }
    return result;
  }
  return rows_[static_cast<std::size_t>(select & 0x0f)];
}

std::vector<emu::KeyboardRow> Keyboard::layout() const {
  std::vector<emu::KeyboardRow> rows;
  for (const auto* line : kLayout) {
    auto& row = rows.emplace_back();
    std::istringstream tokens(line);
    std::string token;
    while (tokens >> token) {
      if (token.starts_with('#')) {
        // A gap between the main block and the keypad.
        auto& gap = row.keys.emplace_back();
        gap.width = static_cast<float>(token[1] - '0');
        continue;
      }
      auto& key = row.keys.emplace_back();
      key.control = control_for(token);
      key.label = display_legend(token);
      const auto alt = alt_legend(token);
      if (!alt.empty()) {
        key.alt = std::string(alt);
      }
      key.width = key_width(token);
      key.modifier = token == "SHIFT" || token == "CTRL" || token == "GRPH" || token == "KANA" || token == "SLOCK";
      key.sticky = key.modifier && token != "SLOCK" && token != "KANA";
      key.accent = token.starts_with('F') && token.size() > 1;
    }
  }
  return rows;
}

std::map<std::string, std::string> Keyboard::bindings() {
  std::map<std::string, std::string> keys{{"Key KJ1", "Numlock"},
                                          {"Key KJ2", "Keypad Enter"},
                                          {"Key RETURN", "Return"},
                                          {"Key SPACE", "Space"},
                                          {"Key SHIFT", "Left Shift, Right Shift"},
                                          {"Key CTRL", "Left Ctrl, Right Ctrl"},
                                          {"Key TAB", "Tab"},
                                          {"Key BREAK", "Escape"},
                                          {"Key ESC", "`"},
                                          {"Key SLOCK", "CapsLock"},
                                          {"Key GRPH", "Left Alt"},
                                          {"Key KANA", "Right Alt"},
                                          {"Key BACKSPACE", "Backspace"},
                                          {"Key CLR", "Home"},
                                          {"Key INST", "Insert"},
                                          {"Key COPY", "PrintScreen"},
                                          {"Key HELP", "Delete"},
                                          {"Key LOGO", "Menu"},
                                          {"Key :", "'"},
                                          {"Key ^", "="},
                                          {"Key @", "["},
                                          {"Key [", "]"},
                                          {"Key ]", "\\"},
                                          {"Key \xC2\xA5", "PageDown"},
                                          {"Key _", "PageUp"},
                                          {"P1 Up", "Keypad 8"},
                                          {"P1 Down", "Keypad 2"},
                                          {"P1 Left", "Keypad 4"},
                                          {"P1 Right", "Keypad 6"},
                                          {"P1 Fire 1", "Keypad 0"},
                                          {"P1 Fire 2", "Keypad ."}};
  for (const char* label : {"A",    "B",    "C",     "D",  "E",  "F",  "G",  "H",  "I",  "J",  "K",  "L",  "M",  "N",
                            "O",    "P",    "Q",     "R",  "S",  "T",  "U",  "V",  "W",  "X",  "Y",  "Z",  "0",  "1",
                            "2",    "3",    "4",     "5",  "6",  "7",  "8",  "9",  "-",  ";",  ",",  ".",  "/",  "Up",
                            "Down", "Left", "Right", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10"}) {
    keys[control_for(label)] = label;
  }
  for (const char* label : {"KP0", "KP1", "KP2", "KP3", "KP4", "KP5", "KP6", "KP7", "KP8", "KP9"}) {
    keys[control_for(label)] = std::string("Keypad ") + (label + 2);
  }
  keys["Key KP+"] = "Keypad +";
  keys["Key KP-"] = "Keypad -";
  keys["Key KP*"] = "Keypad *";
  keys["Key KP/"] = "Keypad /";
  keys["Key KP,"] = "Keypad ,";
  keys["Key KP."] = "Keypad .";
  return keys;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] { archive.sync_array("rows", std::span(rows_)); });
}
} // namespace vitrine::cores::mz2500

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/c65/osk.h"

#include <initializer_list>
#include <string>
#include <utility>

namespace vitrine::cores::c65 {

namespace {

using emu::KeyboardRow;
using emu::KeyCap;
using emu::KeyLegend;
using Place = KeyLegend::Place;

constexpr const char* kLeftArrow = "\xE2\x86\x90";
constexpr const char* kUpArrow = "\xE2\x86\x91";
constexpr const char* kRightArrow = "\xE2\x86\x92";
constexpr const char* kDownArrow = "\xE2\x86\x93";
constexpr const char* kPi = "\xCF\x80";
constexpr const char* kPound = "\xC2\xA3";

KeyCap key(std::string control, std::string main, std::string above = {}, float width = 1.0f) {
  KeyCap cap;
  cap.control = "Key " + std::move(control);
  cap.label = main;
  cap.width = width;
  if (!above.empty()) {
    cap.legends.push_back({Place::Top, std::move(above)});
  }
  cap.legends.push_back({Place::Main, std::move(main)});
  return cap;
}

KeyCap word(std::string control, std::string text, float width = 1.0f, bool sticky = false) {
  KeyCap cap = key(std::move(control), std::move(text), {}, width);
  cap.modifier = true;
  cap.sticky = sticky;
  return cap;
}

// The keys that the C64 has not got, in a darker grey.
KeyCap grey(std::string control, std::string text, float width = 1.0f, bool sticky = false) {
  KeyCap cap = word(std::move(control), std::move(text), width, sticky);
  cap.modifier = false;
  cap.accent = true;
  return cap;
}

KeyCap function_key(int number) {
  const std::string name = "F" + std::to_string(number);
  return grey(name, name + " F" + std::to_string(number + 1));
}

KeyCap gap(float width) {
  KeyCap cap;
  cap.width = width;
  return cap;
}

void add_letters(KeyboardRow& row, std::initializer_list<const char*> letters) {
  for (const char* letter : letters) {
    row.keys.push_back(key(letter, letter));
  }
}

} // namespace

std::vector<KeyboardRow> keyboard_rows() {
  constexpr float kGroupGap = 1.0f;
  std::vector<KeyboardRow> rows(6);

  rows[0].keys = {word("Run/Stop", "RUN STOP"), gap(kGroupGap),
                  grey("Esc", "ESC"),           grey("Alt", "ALT", 1.0f, true),
                  grey("Caps Lock", "CAPS LOCK"), grey("No Scroll", "NO SCRL"),
                  gap(kGroupGap),               function_key(1),
                  function_key(3),              function_key(5),
                  function_key(7),              gap(kGroupGap),
                  function_key(9),              function_key(11),
                  function_key(13),             word("Help", "HELP")};

  rows[1].keys = {key("Left Arrow", kLeftArrow), key("1", "1", "!"), key("2", "2", "\""), key("3", "3", "#"),
                  key("4", "4", "$"),            key("5", "5", "%"), key("6", "6", "&"),  key("7", "7", "'"),
                  key("8", "8", "("),            key("9", "9", ")"), key("0", "0"),       key("Plus", "+"),
                  key("Minus", "-"),             key("Pound", kPound), word("Clear/Home", "CLR HOME"),
                  word("Insert/Delete", "INST DEL")};

  rows[2].keys = {grey("Tab", "TAB", 1.5f)};
  add_letters(rows[2], {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P"});
  rows[2].keys.push_back(key("At", "@"));
  rows[2].keys.push_back(key("Asterisk", "*"));
  rows[2].keys.push_back(key("Up Arrow", kUpArrow, kPi));
  rows[2].keys.push_back(word("Restore", "RESTORE", 1.5f));

  rows[3].keys = {word("Control", "CTRL", 1.0f, true), word("Lck", "SHIFT LOCK")};
  add_letters(rows[3], {"A", "S", "D", "F", "G", "H", "J", "K", "L"});
  rows[3].keys.push_back(key("Colon", ":", "["));
  rows[3].keys.push_back(key("Semicolon", ";", "]"));
  rows[3].keys.push_back(key("Equal", "="));
  rows[3].keys.push_back(word("Return", "RETURN", 2.0f));

  rows[4].keys = {word("Commodore", "C=", 1.0f, true), word("Left Shift", "SHIFT", 1.5f, true)};
  add_letters(rows[4], {"Z", "X", "C", "V", "B", "N", "M"});
  rows[4].keys.push_back(key("Comma", ",", "<"));
  rows[4].keys.push_back(key("Period", ".", ">"));
  rows[4].keys.push_back(key("Slash", "/", "?"));
  rows[4].keys.push_back(word("Right Shift", "SHIFT", 1.5f, true));
  rows[4].keys.push_back(grey("Cursor Up", kUpArrow));
  rows[4].keys.push_back(gap(1.0f));

  rows[5].indent = 3.0f;
  rows[5].keys = {key("Space", "", {}, 9.0f), gap(1.0f), grey("Cursor Left", kLeftArrow),
                  grey("Cursor Up/Down", kDownArrow), grey("Cursor Left/Right", kRightArrow)};
  return rows;
}

} // namespace vitrine::cores::c65

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The keypad's matrix is from Acorn's "Keyboard, Display & Cassette Interface" circuit diagram (1979), and the
// panel's layout from photographs of the board. The ASCII keyboard's codes were compared with MAME's acrnsys_kbd.cpp
// (BSD-3-Clause), and its layout is from photographs of a System 3's.

#include "cores/acornsys/keyboard.h"

#include "emu/state_archive.h"

#include <utility>

namespace vitrine::cores::acornsys {

namespace {

constexpr PadKey kPadKeys[] = {
    {"Key 0", "0", 0, 2, 0, 4},
    {"Key 1", "1", 1, 2, 1, 4},
    {"Key 2", "2", 2, 2, 2, 4},
    {"Key 3", "3", 3, 2, 3, 4},
    {"Key 4", "4", 4, 2, 0, 3},
    {"Key 5", "5", 5, 2, 1, 3},
    {"Key 6", "6", 6, 2, 2, 3},
    {"Key 7", "7", 7, 2, 3, 3},
    {"Key 8", "8", 0, 0, 0, 2},
    {"Key 9", "9", 1, 0, 1, 2},
    {"Key A", "a", 2, 0, 2, 2},
    {"Key B", "b", 3, 0, 3, 2},
    {"Key C", "c", 4, 0, 0, 1},
    {"Key D", "d", 5, 0, 1, 1},
    {"Key E", "e", 6, 0, 2, 1},
    {"Key F", "f", 7, 0, 3, 1},
    {"Key M", "m", 0, 1, 4, 1},
    {"Key G", "g", 1, 1, 4, 2},
    {"Key P", "p", 2, 1, 4, 3},
    {"Key S", "s", 3, 1, 4, 4},
    {"Key L", "l", 4, 1, 5, 1},
    {"Key R", "r", 5, 1, 5, 2},
    {"Key Up", "^", 6, 1, 5, 3},
    {"Key Down", "v", 7, 1, 5, 4},
    {"Key RST", "rst", PadKey::kReset, 0, 5, 0},
};

constexpr Key letter(const char* control, char c) {
  return {control, KeyKind::Character, static_cast<std::uint8_t>(c + 0x20), static_cast<std::uint8_t>(c)};
}

constexpr Key character(const char* control, int plain, int shifted) {
  return {control, KeyKind::Character, static_cast<std::uint8_t>(plain), static_cast<std::uint8_t>(shifted)};
}

constexpr Key kKeys[] = {
    character("Key ESC", 0x1B, 0x1B),
    character("Key 1", '1', '!'),
    character("Key 2", '2', '"'),
    character("Key 3", '3', '#'),
    character("Key 4", '4', '$'),
    character("Key 5", '5', '%'),
    character("Key 6", '6', '&'),
    character("Key 7", '7', '\''),
    character("Key 8", '8', '('),
    character("Key 9", '9', ')'),
    character("Key 0", '0', '0'),
    character("Key Minus", '-', '='),
    character("Key Colon", ':', '*'),
    character("Key Caret", '^', '~'),
    character("Key BACK SPACE", 0x08, 0x08),
    {"Key BREAK", KeyKind::Break, 0, 0},
    character("Key TAB", 0x09, 0x09),
    letter("Key Q", 'Q'),
    letter("Key W", 'W'),
    letter("Key E", 'E'),
    letter("Key R", 'R'),
    letter("Key T", 'T'),
    letter("Key Y", 'Y'),
    letter("Key U", 'U'),
    letter("Key I", 'I'),
    letter("Key O", 'O'),
    letter("Key P", 'P'),
    character("Key At", '@', '`'),
    character("Key Backslash", '\\', '|'),
    character("Key LINE FEED", 0x0A, 0x0A),
    character("Key DELETE", 0x7F, 0x7F),
    {"Key CTRL", KeyKind::Control, 0, 0},
    {"Key CAPS LOCK", KeyKind::CapsLock, 0, 0},
    letter("Key A", 'A'),
    letter("Key S", 'S'),
    letter("Key D", 'D'),
    letter("Key F", 'F'),
    letter("Key G", 'G'),
    letter("Key H", 'H'),
    letter("Key J", 'J'),
    letter("Key K", 'K'),
    letter("Key L", 'L'),
    character("Key Semicolon", ';', '+'),
    character("Key Left Bracket", '[', '{'),
    character("Key Right Bracket", ']', '}'),
    character("Key RETURN", 0x0D, 0x0D),
    {"Key SHIFT LOCK", KeyKind::ShiftLock, 0, 0},
    {"Key Left SHIFT", KeyKind::Shift, 0, 0},
    letter("Key Z", 'Z'),
    letter("Key X", 'X'),
    letter("Key C", 'C'),
    letter("Key V", 'V'),
    letter("Key B", 'B'),
    letter("Key N", 'N'),
    letter("Key M", 'M'),
    character("Key Comma", ',', '<'),
    character("Key Period", '.', '>'),
    character("Key Slash", '/', '?'),
    {"Key Right SHIFT", KeyKind::Shift, 0, 0},
    {"Key REPEAT", KeyKind::Repeat, 0, 0},
    {"Key BLANK", KeyKind::Blank, 0, 0},
    character("Key SPACE", ' ', ' '),
};

using emu::KeyboardRow;
using emu::KeyCap;
using Place = emu::KeyLegend::Place;

KeyCap key(std::string control, std::string main, std::string above = {}) {
  KeyCap cap;
  cap.control = "Key " + std::move(control);
  cap.label = main;
  if (!above.empty()) {
    cap.legends.push_back({Place::Top, std::move(above)});
  }
  cap.legends.push_back({Place::Main, std::move(main)});
  return cap;
}

KeyCap word(std::string control, std::string text, float width = 1.0f, bool sticky = false) {
  KeyCap cap = key(std::move(control), std::move(text));
  cap.width = width;
  cap.modifier = true;
  cap.sticky = sticky;
  return cap;
}

KeyCap gap(float width) {
  KeyCap cap;
  cap.width = width;
  return cap;
}

} // namespace

std::span<const PadKey> pad_keys() { return kPadKeys; }

std::vector<KeyboardRow> pad_layout() {
  std::vector<KeyboardRow> rows(5);
  rows[0].keys.push_back(gap(5.5f));
  rows[0].keys.push_back(word("RST", "rst"));
  for (int row = 1; row < 5; ++row) {
    for (int column = 0; column < 6; ++column) {
      if (column == 4) {
        rows[static_cast<std::size_t>(row)].keys.push_back(gap(0.5f));
      }
      for (const PadKey& pad : kPadKeys) {
        if (pad.panel_row == row && pad.panel_column == column) {
          KeyCap cap;
          cap.control = pad.control;
          const std::string legend = pad.legend;
          cap.label = legend == "^" ? "\xE2\x86\x91" : legend == "v" ? "\xE2\x86\x93" : legend;  // the arrows
          cap.legends.push_back({Place::Main, cap.label});
          rows[static_cast<std::size_t>(row)].keys.push_back(std::move(cap));
        }
      }
    }
  }
  return rows;
}

std::span<const Key> keys() { return kKeys; }

std::vector<KeyboardRow> keyboard_rows() {
  return {
      {{word("ESC", "ESC"), key("1", "1", "!"), key("2", "2", "\""), key("3", "3", "#"), key("4", "4", "$"),
        key("5", "5", "%"), key("6", "6", "&"), key("7", "7", "'"), key("8", "8", "("), key("9", "9", ")"),
        key("0", "0"), key("Minus", "-", "="), key("Colon", ":", "*"), key("Caret", "^", "~"),
        word("BACK SPACE", "BACK SPACE"), word("BREAK", "BREAK")},
       0.0f},
      {{word("TAB", "TAB", 1.5f), key("Q", "Q"), key("W", "W"), key("E", "E"), key("R", "R"), key("T", "T"),
        key("Y", "Y"), key("U", "U"), key("I", "I"), key("O", "O"), key("P", "P"), key("At", "@", "`"),
        key("Backslash", "\\", "|"), word("LINE FEED", "LINE FEED"), word("DELETE", "DELETE")},
       0.0f},
      {{word("CTRL", "CTRL", 1.0f, true), word("CAPS LOCK", "CAPS LOCK"), key("A", "A"), key("S", "S"), key("D", "D"),
        key("F", "F"), key("G", "G"), key("H", "H"), key("J", "J"), key("K", "K"), key("L", "L"),
        key("Semicolon", ";", "+"), key("Left Bracket", "[", "{"), key("Right Bracket", "]", "}"),
        word("RETURN", "RETURN", 2.0f)},
       0.0f},
      {{word("SHIFT LOCK", "SHIFT LOCK"), word("Left SHIFT", "SHIFT", 1.5f, true), key("Z", "Z"), key("X", "X"),
        key("C", "C"), key("V", "V"), key("B", "B"), key("N", "N"), key("M", "M"), key("Comma", ",", "<"),
        key("Period", ".", ">"), key("Slash", "/", "?"), word("Right SHIFT", "SHIFT", 1.5f, true),
        word("REPEAT", "REPEAT", 1.0f, true), word("BLANK", "BLANK")},
       0.0f},
      {{word("SPACE", "", 9.0f)}, 2.75f},
  };
}

std::map<std::string, std::string> bindings() {
  std::map<std::string, std::string> map{
      {"Key ESC", "Escape"},
      {"Key SPACE", "Space"},
      {"Key RETURN", "Return"},
      {"Key DELETE", "Backspace"},
      {"Key BACK SPACE", "Left"},
      {"Key LINE FEED", "Right Alt"},
      {"Key TAB", "Tab"},
      {"Key CTRL", "Left Ctrl"},
      {"Key CAPS LOCK", "CapsLock"},
      {"Key SHIFT LOCK", "Left Alt"},
      {"Key Left SHIFT", "Left Shift"},
      {"Key Right SHIFT", "Right Shift"},
      {"Key REPEAT", "Right Ctrl"},
      {"Key BLANK", "End"},
      {"Key BREAK", "Insert"},
      {"Key Minus", "-"},
      {"Key Colon", "'"},
      {"Key Semicolon", ";"},
      {"Key Caret", "="},
      {"Key At", "Backquote"},
      {"Key Backslash", "\\"},
      {"Key Left Bracket", "["},
      {"Key Right Bracket", "]"},
      {"Key Comma", ","},
      {"Key Period", "."},
      {"Key Slash", "/"},
      {"Key Up", "Up"},
      {"Key Down", "Down"},
      {"Key RST", "Insert"},
  };
  for (char c = '0'; c <= '9'; ++c) {
    map[std::string("Key ") + c] = std::string(1, c);
  }
  for (char c = 'A'; c <= 'Z'; ++c) {
    map[std::string("Key ") + c] = std::string(1, c);
  }
  return map;
}

// ---- the encoder ----

void Keyboard::set_keys(std::span<const bool> held, std::int64_t now) {
  bool shift = shift_lock_;
  bool control = false;
  bool repeat = false;
  blank_ = false;
  for (std::size_t i = 0; i < std::size(kKeys); ++i) {
    if (!held[i]) {
      continue;
    }
    switch (kKeys[i].kind) {
    case KeyKind::Shift: shift = true; break;
    case KeyKind::Control: control = true; break;
    case KeyKind::Repeat: repeat = true; break;
    case KeyKind::Blank: blank_ = true; break;
    case KeyKind::ShiftLock:
      if (!held_[i]) {
        shift_lock_ = !shift_lock_;
        shift = shift || shift_lock_;
      }
      break;
    case KeyKind::CapsLock:
      if (!held_[i]) {
        caps_lock_ = !caps_lock_;
      }
      break;
    default: break;
    }
  }
  bool any = false;
  for (std::size_t i = 0; i < std::size(kKeys); ++i) {
    if (!held[i] || kKeys[i].kind != KeyKind::Character) {
      continue;
    }
    any = true;
    if (held_[i]) {
      continue;
    }
    // a key that has just gone down: the encoder latches its code
    std::uint8_t code = shift ? kKeys[i].shifted : kKeys[i].plain;
    if (caps_lock_ && code >= 'a' && code <= 'z') {
      code = static_cast<std::uint8_t>(code - 0x20);
    }
    if (control && code >= 0x40 && code < 0x7F) {
      code = static_cast<std::uint8_t>(code & 0x1F);
    }
    code_ = code;
  }
  if (any && !any_) {
    since_ = now;
  }
  any_ = any;
  if (repeat && !repeat_) {
    repeat_since_ = now;
  }
  repeat_ = repeat;
  for (std::size_t i = 0; i < std::size(kKeys); ++i) {
    held_[i] = held[i];
  }
}

std::uint8_t Keyboard::read(std::int64_t now) const {
  const std::int64_t delay = cpu_hz_ / 2;    // half a second
  const std::int64_t half = cpu_hz_ / 20;    // the repeat oscillator's 20 Hz changes the strobe each time
  bool pressed = any_;
  if (repeat_) {
    pressed = ((now - repeat_since_) / half) % 2 == 0;
  } else if (any_ && now - since_ >= delay) {
    pressed = ((now - since_ - delay) / half) % 2 != 0;
  }
  return static_cast<std::uint8_t>(code_ | (pressed ? 0x00 : 0x80));
}

void Keyboard::sync_state(emu::StateArchive& ar) {
  ar.section("Keyboard", 1, [&] {
    ar.sync_array("held", std::span(held_));
    ar.sync("caps_lock", caps_lock_);
    ar.sync("shift_lock", shift_lock_);
    ar.sync("blank", blank_);
    ar.sync("any", any_);
    ar.sync("repeat", repeat_);
    ar.sync("code", code_);
    ar.sync("since", since_);
    ar.sync("repeat_since", repeat_since_);
  });
}

} // namespace vitrine::cores::acornsys

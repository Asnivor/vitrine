// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amiga/amiga_keyboard.h"

#include <array>

namespace vitrine::cores::amiga {

namespace {

// Raw key codes: Amiga Hardware Reference Manual (3rd edition), appendix H, "Keyboard": the codes 0x00-0x67 the
// keyboard sends, the same on every Amiga keyboard (the legends differ by country).
constexpr std::array kKeys = {
    AmigaKey{"Key Esc", 0x45, "Esc"},
    AmigaKey{"Key F1", 0x50, "F1"},
    AmigaKey{"Key F2", 0x51, "F2"},
    AmigaKey{"Key F3", 0x52, "F3"},
    AmigaKey{"Key F4", 0x53, "F4"},
    AmigaKey{"Key F5", 0x54, "F5"},
    AmigaKey{"Key F6", 0x55, "F6"},
    AmigaKey{"Key F7", 0x56, "F7"},
    AmigaKey{"Key F8", 0x57, "F8"},
    AmigaKey{"Key F9", 0x58, "F9"},
    AmigaKey{"Key F10", 0x59, "F10"},
    AmigaKey{"Key Backquote", 0x00, "`"},
    AmigaKey{"Key 1", 0x01, "1"},
    AmigaKey{"Key 2", 0x02, "2"},
    AmigaKey{"Key 3", 0x03, "3"},
    AmigaKey{"Key 4", 0x04, "4"},
    AmigaKey{"Key 5", 0x05, "5"},
    AmigaKey{"Key 6", 0x06, "6"},
    AmigaKey{"Key 7", 0x07, "7"},
    AmigaKey{"Key 8", 0x08, "8"},
    AmigaKey{"Key 9", 0x09, "9"},
    AmigaKey{"Key 0", 0x0A, "0"},
    AmigaKey{"Key Minus", 0x0B, "-"},
    AmigaKey{"Key Equals", 0x0C, "="},
    AmigaKey{"Key Backslash", 0x0D, "\\"},
    AmigaKey{"Key Backspace", 0x41, "Backspace"},
    AmigaKey{"Key Del", 0x46, "Del"},
    AmigaKey{"Key Help", 0x5F, "Help"},
    AmigaKey{"Key Tab", 0x42, "Tab"},
    AmigaKey{"Key Q", 0x10, "Q"},
    AmigaKey{"Key W", 0x11, "W"},
    AmigaKey{"Key E", 0x12, "E"},
    AmigaKey{"Key R", 0x13, "R"},
    AmigaKey{"Key T", 0x14, "T"},
    AmigaKey{"Key Y", 0x15, "Y"},
    AmigaKey{"Key U", 0x16, "U"},
    AmigaKey{"Key I", 0x17, "I"},
    AmigaKey{"Key O", 0x18, "O"},
    AmigaKey{"Key P", 0x19, "P"},
    AmigaKey{"Key Left Bracket", 0x1A, "["},
    AmigaKey{"Key Right Bracket", 0x1B, "]"},
    AmigaKey{"Key Return", 0x44, "Return"},
    AmigaKey{"Key Ctrl", 0x63, "Ctrl"},
    AmigaKey{"Key Caps Lock", 0x62, "Caps Lock"},
    AmigaKey{"Key A", 0x20, "A"},
    AmigaKey{"Key S", 0x21, "S"},
    AmigaKey{"Key D", 0x22, "D"},
    AmigaKey{"Key F", 0x23, "F"},
    AmigaKey{"Key G", 0x24, "G"},
    AmigaKey{"Key H", 0x25, "H"},
    AmigaKey{"Key J", 0x26, "J"},
    AmigaKey{"Key K", 0x27, "K"},
    AmigaKey{"Key L", 0x28, "L"},
    AmigaKey{"Key Semicolon", 0x29, ";"},
    AmigaKey{"Key Apostrophe", 0x2A, "'"},
    AmigaKey{"Key International 1", 0x2B, "#"}, // beside Return on the international keyboards
    AmigaKey{"Key Left Shift", 0x60, "Shift"},
    AmigaKey{"Key International 2", 0x30, "<"}, // beside the left Shift on the international keyboards
    AmigaKey{"Key Z", 0x31, "Z"},
    AmigaKey{"Key X", 0x32, "X"},
    AmigaKey{"Key C", 0x33, "C"},
    AmigaKey{"Key V", 0x34, "V"},
    AmigaKey{"Key B", 0x35, "B"},
    AmigaKey{"Key N", 0x36, "N"},
    AmigaKey{"Key M", 0x37, "M"},
    AmigaKey{"Key Comma", 0x38, ","},
    AmigaKey{"Key Period", 0x39, "."},
    AmigaKey{"Key Slash", 0x3A, "/"},
    AmigaKey{"Key Right Shift", 0x61, "Shift"},
    AmigaKey{"Key Left Alt", 0x64, "Alt"},
    AmigaKey{"Key Left Amiga", 0x66, "A"},
    AmigaKey{"Key Space", 0x40, "Space"},
    AmigaKey{"Key Right Amiga", 0x67, "A"},
    AmigaKey{"Key Right Alt", 0x65, "Alt"},
    AmigaKey{"Key Cursor Up", 0x4C, "Up"},
    AmigaKey{"Key Cursor Left", 0x4F, "Left"},
    AmigaKey{"Key Cursor Down", 0x4D, "Down"},
    AmigaKey{"Key Cursor Right", 0x4E, "Right"},
    AmigaKey{"Key Keypad (", 0x5A, "("},
    AmigaKey{"Key Keypad )", 0x5B, ")"},
    AmigaKey{"Key Keypad /", 0x5C, "/"},
    AmigaKey{"Key Keypad *", 0x5D, "*"},
    AmigaKey{"Key Keypad 7", 0x3D, "7"},
    AmigaKey{"Key Keypad 8", 0x3E, "8"},
    AmigaKey{"Key Keypad 9", 0x3F, "9"},
    AmigaKey{"Key Keypad -", 0x4A, "-"},
    AmigaKey{"Key Keypad 4", 0x2D, "4"},
    AmigaKey{"Key Keypad 5", 0x2E, "5"},
    AmigaKey{"Key Keypad 6", 0x2F, "6"},
    AmigaKey{"Key Keypad +", 0x5E, "+"},
    AmigaKey{"Key Keypad 1", 0x1D, "1"},
    AmigaKey{"Key Keypad 2", 0x1E, "2"},
    AmigaKey{"Key Keypad 3", 0x1F, "3"},
    AmigaKey{"Key Keypad Enter", 0x43, "Enter"},
    AmigaKey{"Key Keypad 0", 0x0F, "0"},
    AmigaKey{"Key Keypad .", 0x3C, "."},
};

emu::KeyCap cap(const char* control, const char* label, float width = 1.0f) {
  emu::KeyCap key;
  key.control = control;
  key.label = label;
  key.width = width;
  return key;
}

emu::KeyCap gap(float width) {
  emu::KeyCap key;
  key.width = width;
  return key;
}

} // namespace

std::span<const AmigaKey> keys() {
  return kKeys;
}

std::vector<emu::KeyboardRow> keyboard_layout() {
  // The A500's keyboard (USA), row by row: the function row, then the main block with the cursor keys and the
  // numeric pad to its right. In key widths: Del and Help, the cursor keys' inverted T (Up over Down) and the pad's
  // columns line up from row to row; the pad starts 18.5 keys in.
  std::vector<emu::KeyboardRow> rows(6);
  rows[0].keys = {cap("Key Esc", "Esc"), gap(0.5f),       cap("Key F1", "F1"), cap("Key F2", "F2"),
                  cap("Key F3", "F3"),   cap("Key F4", "F4"), cap("Key F5", "F5"), gap(0.5f),
                  cap("Key F6", "F6"),   cap("Key F7", "F7"), cap("Key F8", "F8"), cap("Key F9", "F9"),
                  cap("Key F10", "F10")};
  rows[1].keys = {cap("Key Backquote", "`"), cap("Key 1", "1"),         cap("Key 2", "2"),
                  cap("Key 3", "3"),         cap("Key 4", "4"),         cap("Key 5", "5"),
                  cap("Key 6", "6"),         cap("Key 7", "7"),         cap("Key 8", "8"),
                  cap("Key 9", "9"),         cap("Key 0", "0"),         cap("Key Minus", "-"),
                  cap("Key Equals", "="),    cap("Key Backslash", "\\"), cap("Key Backspace", "Bksp"),
                  gap(0.5f),                 cap("Key Del", "Del"),     cap("Key Help", "Help", 1.5f),
                  gap(0.5f),                 cap("Key Keypad (", "("),  cap("Key Keypad )", ")"),
                  cap("Key Keypad /", "/"),  cap("Key Keypad *", "*")};
  rows[2].keys = {cap("Key Tab", "Tab", 1.5f), cap("Key Q", "Q"), cap("Key W", "W"), cap("Key E", "E"),
                  cap("Key R", "R"),           cap("Key T", "T"), cap("Key Y", "Y"), cap("Key U", "U"),
                  cap("Key I", "I"),           cap("Key O", "O"), cap("Key P", "P"), cap("Key Left Bracket", "["),
                  cap("Key Right Bracket", "]"), cap("Key Return", "Return", 1.5f), gap(3.5f),
                  cap("Key Keypad 7", "7"),    cap("Key Keypad 8", "8"), cap("Key Keypad 9", "9"),
                  cap("Key Keypad -", "-")};
  rows[3].keys = {cap("Key Ctrl", "Ctrl"),     cap("Key Caps Lock", "Caps"),   cap("Key A", "A"),
                  cap("Key S", "S"),           cap("Key D", "D"),              cap("Key F", "F"),
                  cap("Key G", "G"),           cap("Key H", "H"),              cap("Key J", "J"),
                  cap("Key K", "K"),           cap("Key L", "L"),              cap("Key Semicolon", ";"),
                  cap("Key Apostrophe", "'"),  cap("Key International 1", "#"), gap(2.5f),
                  cap("Key Cursor Up", "\xE2\x86\x91"), gap(1.0f), cap("Key Keypad 4", "4"),
                  cap("Key Keypad 5", "5"),    cap("Key Keypad 6", "6"),       cap("Key Keypad +", "+")};
  rows[4].keys = {cap("Key Left Shift", "Shift", 1.5f), cap("Key International 2", "<"),
                  cap("Key Z", "Z"),                    cap("Key X", "X"),
                  cap("Key C", "C"),                    cap("Key V", "V"),
                  cap("Key B", "B"),                    cap("Key N", "N"),
                  cap("Key M", "M"),                    cap("Key Comma", ","),
                  cap("Key Period", "."),               cap("Key Slash", "/"),
                  cap("Key Right Shift", "Shift", 2.5f), gap(0.5f),
                  cap("Key Cursor Left", "\xE2\x86\x90"), cap("Key Cursor Down", "\xE2\x86\x93"),
                  cap("Key Cursor Right", "\xE2\x86\x92"),
                  cap("Key Keypad 1", "1"),             cap("Key Keypad 2", "2"),
                  cap("Key Keypad 3", "3"),             cap("Key Keypad Enter", "Enter")};
  rows[5].keys = {gap(1.5f),
                  cap("Key Left Alt", "Alt", 1.25f),
                  cap("Key Left Amiga", "A", 1.25f),
                  cap("Key Space", "", 9.0f),
                  cap("Key Right Amiga", "A", 1.25f),
                  cap("Key Right Alt", "Alt", 1.25f),
                  gap(3.0f),
                  cap("Key Keypad 0", "0", 2.0f),
                  cap("Key Keypad .", "."),
                  cap("Key Keypad Enter", "")}; // Enter is two rows tall: its lower half
  // The A500's grey keys: the function row, the editing and modifier keys and the cursor keys; the letters, digits,
  // punctuation, Space and the numeric pad are off-white.
  for (emu::KeyboardRow& row : rows) {
    for (emu::KeyCap& key : row.keys) {
      const std::string& control = key.control;
      const bool grey = control.starts_with("Key F") && control.size() > 5 && control[5] >= '0' && control[5] <= '9';
      key.modifier = grey || control == "Key Esc" || control == "Key Del" || control == "Key Help" ||
                     control == "Key Tab" || control == "Key Ctrl" || control == "Key Caps Lock" ||
                     control == "Key Left Shift" || control == "Key Right Shift" || control == "Key Left Alt" ||
                     control == "Key Right Alt" || control == "Key Left Amiga" || control == "Key Right Amiga" ||
                     control == "Key Return" || control == "Key Backspace" || control.starts_with("Key Cursor");
    }
  }
  return rows;
}

std::map<std::string, std::string> default_bindings() {
  // The PC key in the Amiga key's place.
  std::map<std::string, std::string> bindings{
      {"Key F1", "F1"},
      {"Key F2", "F2"},
      {"Key F3", "F3"},
      {"Key F4", "F4"},
      {"Key F5", "F5"},
      {"Key F6", "F6"},
      {"Key F7", "F7"},
      {"Key F8", "F8"},
      {"Key F9", "F9"},
      {"Key F10", "F10"},
      {"Key International 2", "NonUSBackslash"},
      {"Key Keypad (", "Insert"},
      {"Key Keypad )", "Home"},
      {"Key Esc", "Escape"},
      {"Key Backquote", "`"},
      {"Key Minus", "-"},
      {"Key Equals", "="},
      {"Key Backslash", "\\"},
      {"Key Backspace", "Backspace"},
      {"Key Del", "Delete"},
      {"Key Help", "End"},
      {"Key Tab", "Tab"},
      {"Key Left Bracket", "["},
      {"Key Right Bracket", "]"},
      {"Key Return", "Return"},
      {"Key Ctrl", "Left Ctrl"},
      {"Key Caps Lock", "CapsLock"},
      {"Key Semicolon", ";"},
      {"Key Apostrophe", "'"},
      {"Key International 1", "#"},
      {"Key Left Shift", "Left Shift"},
      {"Key Right Shift", "Right Shift"},
      {"Key Comma", ","},
      {"Key Period", "."},
      {"Key Slash", "/"},
      {"Key Left Alt", "Left Alt"},
      {"Key Left Amiga", "Left GUI"},
      {"Key Space", "Space"},
      {"Key Right Amiga", "Right GUI"},
      {"Key Right Alt", "Right Alt"},
      {"Key Cursor Up", "Up"},
      {"Key Cursor Left", "Left"},
      {"Key Cursor Down", "Down"},
      {"Key Cursor Right", "Right"},
      {"Key Keypad /", "Keypad /"},
      {"Key Keypad *", "Keypad *"},
      {"Key Keypad -", "Keypad -"},
      {"Key Keypad +", "Keypad Plus"},
      {"Key Keypad Enter", "Keypad Enter"},
      {"Key Keypad .", "Keypad ."},
  };
  for (const char* letter : {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
                             "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"}) {
    bindings[std::string("Key ") + letter] = letter;
  }
  for (char digit = '0'; digit <= '9'; ++digit) {
    bindings[std::string("Key ") + digit] = std::string(1, digit);
    bindings[std::string("Key Keypad ") + digit] = std::string("Keypad ") + digit;
  }
  // The second port is the one that games read, so the first gamepad is its joystick (or CD32 pad), even with another
  // joystick in the mouse's port. (On the cursor keys it would clash with the Amiga's own.)
  for (const std::string direction : {"Up", "Down", "Left", "Right"}) {
    bindings["P2 " + direction] = "Pad1 " + direction + ", Pad1 LStick" + direction;
  }
  bindings.insert({{"P2 Fire", "Pad1 A"},
                   {"P2 Fire 2", "Pad1 B"},
                   {"P2 Green", "Pad1 X"},
                   {"P2 Yellow", "Pad1 Y"},
                   {"P2 Reverse", "Pad1 LB"},
                   {"P2 Forward", "Pad1 RB"},
                   {"P2 Play", "Pad1 Start"},
                   {"P1 Mouse Left", "Mouse Left"},
                   {"P1 Mouse Right", "Mouse Right"}});
  return bindings;
}

} // namespace vitrine::cores::amiga

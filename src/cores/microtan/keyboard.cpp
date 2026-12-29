// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders: Nigel Barnes
// Derived from: MAME @ db241df3f0 src/devices/bus/tanbus/keyboard/mt009.cpp (the key table and scan),
//   mt006.cpp (the hex keypad) and keyboard.cpp (the keyboard interface)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/microtan/keyboard.h"

#include <string_view>

namespace vitrine::cores::microtan {

namespace {

using emu::KeyboardRow;
using emu::KeyCap;

// MAME mt009.cpp: keyboard[modifier][row][column], modifier bits: 1 Shift, 2 Control, 4 Caps Lock.
constexpr std::uint8_t kKeyTable[8][9][8] = {
    {
        /* normal */
        {27, '1', '2', '3', '4', '5', '6', '7'},
        {'8', '9', '0', ':', '-', 12, 127, '^'},
        {'q', 'w', 'e', 'r', 't', 'y', 'u', 'i'},
        {'o', 'p', '[', ']', 13, 3, 0, 0},
        {'a', 's', 'd', 'f', 'g', 'h', 'j', 'k'},
        {'l', ';', '@', '\\', 0, 'z', 'x', 'c'},
        {'v', 'b', 'n', 'm', ',', '.', '/', 0},
        {10, ' ', '-', ',', 13, '.', '0', '1'},
        {'2', '3', '4', '5', '6', '7', '8', '9'},
    },
    {
        /* Shift */
        {27, '!', '"', '#', '$', '%', '&', '\''},
        {'(', ')', '~', '*', '=', 12, 127, '_'},
        {'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I'},
        {'O', 'P', '{', '}', 13, 3, 0, 0},
        {'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K'},
        {'L', '+', '`', '|', 0, 'Z', 'X', 'C'},
        {'V', 'B', 'N', 'M', '<', '>', '?', 0},
        {10, ' ', '-', ',', 13, '.', '0', '1'},
        {'2', '3', '4', '5', '6', '7', '8', '9'},
    },
    {
        /* Control */
        {27, '1', '2', '3', '4', '5', '6', '7'},
        {'8', '9', '0', ':', '-', '`', 127, 30},
        {17, 23, 5, 18, 20, 25, 21, 9},
        {15, 16, 27, 29, 13, 3, 0, 0},
        {1, 19, 4, 6, 7, 8, 10, 11},
        {12, ';', '@', 28, 0, 26, 24, 3},
        {22, 2, 14, 13, ',', '.', '/', 0},
        {10, ' ', '-', ',', 13, '.', '0', '1'},
        {'2', '3', '4', '5', '6', '7', '8', '9'},
    },
    {
        /* Shift+Control */
        {27, '!', '"', '#', '$', '%', '&', '\''},
        {'(', ')', '~', '*', '=', 12, 127, 31},
        {17, 23, 5, 18, 20, 25, 21, 9},
        {15, 16, 27, 29, 13, 127, 0, 0},
        {1, 19, 4, 6, 7, 8, 10, 11},
        {12, '+', '`', 28, 0, 26, 24, 3},
        {22, 2, 14, 13, ',', '.', '/', 0},
        {10, ' ', '-', ',', 13, '.', '0', '1'},
        {'2', '3', '4', '5', '6', '7', '8', '9'},
    },
    {
        /* Caps Lock */
        {27, '1', '2', '3', '4', '5', '6', '7'},
        {'8', '9', '0', ':', '-', 12, 127, '^'},
        {'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I'},
        {'O', 'P', '[', ']', 13, 3, 0, 0},
        {'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K'},
        {'L', ';', '@', '\\', 0, 'Z', 'X', 'C'},
        {'V', 'B', 'N', 'M', ',', '.', '/', 0},
        {10, ' ', '-', ',', 13, '.', '0', '1'},
        {'2', '3', '4', '5', '6', '7', '8', '9'},
    },
    {
        /* Shift+Caps Lock */
        {27, '!', '"', '#', '$', '%', '&', '\''},
        {'(', ')', '~', '*', '=', 12, 127, '_'},
        {'q', 'w', 'e', 'r', 't', 'y', 'u', 'i'},
        {'o', 'p', '{', '}', 13, 3, 0, 0},
        {'a', 's', 'd', 'f', 'g', 'h', 'j', 'k'},
        {'l', '+', '`', '|', 0, 'z', 'x', 'c'},
        {'v', 'b', 'n', 'm', '<', '>', '?', 0},
        {10, ' ', '-', ',', 13, '.', '0', '1'},
        {'2', '3', '4', '5', '6', '7', '8', '9'},
    },
    {
        /* Control+Caps Lock */
        {27, '1', '2', '3', '4', '5', '6', '7'},
        {'8', '9', '0', ':', '-', 12, 127, 9},
        {17, 23, 5, 18, 20, 25, 21, 9},
        {15, 16, 27, 29, 13, 127, 0, 0},
        {1, 19, 4, 6, 7, 8, 10, 11},
        {12, ';', 39, 28, 0, 26, 24, 3},
        {22, 2, 14, 13, ',', '.', '/', 0},
        {10, ' ', '-', ',', 13, '.', '0', '1'},
        {'2', '3', '4', '5', '6', '7', '8', '9'},
    },
    {
        /* Shift+Control+Caps Lock */
        {27, '!', '"', '#', '$', '%', '&', '\''},
        {'(', ')', '~', '*', '=', 12, 127, 9},
        {17, 23, 5, 18, 20, 25, 21, 9},
        {15, 16, 27, 29, 13, 127, 0, 0},
        {1, 19, 4, 6, 7, 8, 10, 11},
        {12, ':', '"', 28, 0, 26, 24, 3},
        {22, 2, 14, 13, ',', '.', '/', 0},
        {10, ' ', '-', ',', 13, '.', '0', '1'},
        {'2', '3', '4', '5', '6', '7', '8', '9'},
    },
};

// The MT009's matrix keys, in physical order: the top row left to right, the main rows, then the
// numeric keypad at the right. Row 3 bit 7 is the ALFA LOCK latch, which the core toggles.
constexpr MatrixKey kMt009Physical[] = {
    // top row (16)
    {"ESC", 0, 0},
    {"1", 0, 1},
    {"2", 0, 2},
    {"3", 0, 3},
    {"4", 0, 4},
    {"5", 0, 5},
    {"6", 0, 6},
    {"7", 0, 7},
    {"8", 1, 0},
    {"9", 1, 1},
    {"0", 1, 2},
    {":", 1, 3},
    {"-", 1, 4},
    {"NEW PAGE", 1, 5},
    {"RUB OUT", 1, 6},
    {"Up Arrow", 1, 7},
    // Q row (13)
    {"Q", 2, 0},
    {"W", 2, 1},
    {"E", 2, 2},
    {"R", 2, 3},
    {"T", 2, 4},
    {"Y", 2, 5},
    {"U", 2, 6},
    {"I", 2, 7},
    {"O", 3, 0},
    {"P", 3, 1},
    {"[", 3, 2},
    {"]", 3, 3},
    {"RETURN", 3, 4},
    // A row (12)
    {"A", 4, 0},
    {"S", 4, 1},
    {"D", 4, 2},
    {"F", 4, 3},
    {"G", 4, 4},
    {"H", 4, 5},
    {"J", 4, 6},
    {"K", 4, 7},
    {"L", 5, 0},
    {";", 5, 1},
    {"@", 5, 2},
    {"\\", 5, 3},
    // Z row (12)
    {"SHIFT (L)", 5, 4},
    {"Z", 5, 5},
    {"X", 5, 6},
    {"C", 5, 7},
    {"V", 6, 0},
    {"B", 6, 1},
    {"N", 6, 2},
    {"M", 6, 3},
    {",", 6, 4},
    {".", 6, 5},
    {"/", 6, 6},
    {"SHIFT (R)", 6, 7},
    // bottom row (5)
    {"CTRL", 3, 6},
    {"ALFA LOCK", 3, 7},
    {"BREAK", 3, 5},
    {"SPACE", 7, 1},
    {"LINE FEED", 7, 0},
    // numeric keypad, four rows at the right (14)
    {"7 (KP)", 8, 5},
    {"8 (KP)", 8, 6},
    {"9 (KP)", 8, 7},
    {"- (KP)", 7, 2},
    {"4 (KP)", 8, 2},
    {"5 (KP)", 8, 3},
    {"6 (KP)", 8, 4},
    {", (KP)", 7, 3},
    {"1 (KP)", 7, 7},
    {"2 (KP)", 8, 0},
    {"3 (KP)", 8, 1},
    {"ENTER (KP)", 7, 4},
    {"0 (KP)", 7, 6},
    {". (KP)", 7, 5},
};

// The MT006 hex keypad: column 0-3 (the low nibble written to &BFF2) and bit 0-4 (the read data).
constexpr MatrixKey kMt006Keys[] = {
    {"Hex 0", 0, 0},   {"Hex 1", 1, 0},     {"Hex 2", 2, 0},      {"Hex 3 '", 3, 0},   {"Hex 4", 0, 1},
    {"Hex 5 O", 1, 1}, {"Hex 6 C", 2, 1},   {"Hex 7 R", 3, 1},    {"Hex 8 P", 0, 2},   {"Hex 9 ESC", 1, 2},
    {"Hex A", 2, 2},   {"Hex B L", 3, 2},   {"Hex C M", 0, 3},    {"Hex D G", 1, 3},   {"Hex E S", 2, 3},
    {"Hex F N", 3, 3}, {"Hex SHIFT", 0, 4}, {"Hex LF DEL", 1, 4}, {"Hex CR SP", 2, 4},
};

KeyCap key_cap(std::string control, std::string label, std::string alt, float width = 1.0f, bool modifier = false,
               bool sticky = false) {
  KeyCap cap;
  cap.control = "Key " + std::move(control);
  cap.label = std::move(label);
  cap.alt = std::move(alt);
  cap.width = width;
  cap.modifier = modifier;
  cap.sticky = sticky;
  return cap;
}

KeyCap gap(float width) {
  KeyCap cap;
  cap.width = width;
  return cap;
}

} // namespace

std::span<const MatrixKey> mt009_matrix_keys() { return kMt009Physical; }
std::span<const MatrixKey> mt006_matrix_keys() { return kMt006Keys; }

std::vector<KeyboardRow> mt009_keyboard_rows() {
  // The physical rows of the MT009, key for key, with the numeric keypad at the right of the lower
  // four rows. Wide keys are SPACE (5), SHIFT (2), RETURN (2) and the modifiers (1.5).
  const auto k = [](const char* name, const char* label, const char* alt = "", float width = 1.0f,
                    bool modifier = false,
                    bool sticky = false) { return key_cap(name, label, alt, width, modifier, sticky); };
  std::vector<KeyboardRow> rows;
  rows.push_back({{k("ESC", "ESC", "", 1.2f), k("1", "1", "!"), k("2", "2", "\""), k("3", "3", "#"), k("4", "4", "$"),
                   k("5", "5", "%"), k("6", "6", "&"), k("7", "7", "'"), k("8", "8", "("), k("9", "9", ")"),
                   k("0", "0", "~"), k(":", ":", "*"), k("-", "-", "="), k("NEW PAGE", "NEW PAGE", "", 1.4f),
                   k("RUB OUT", "RUB OUT", "", 1.4f), k("Up Arrow", "\xE2\x86\x91", "_")}});
  rows.push_back({{k("Q", "Q", "q"), k("W", "W", "w"), k("E", "E", "e"), k("R", "R", "r"), k("T", "T", "t"),
                   k("Y", "Y", "y"), k("U", "U", "u"), k("I", "I", "i"), k("O", "O", "o"), k("P", "P", "p"),
                   k("[", "[", "{"), k("]", "]", "}"), k("RETURN", "RETURN", "", 2.0f, true), gap(0.5f),
                   k("7 (KP)", "7"), k("8 (KP)", "8"), k("9 (KP)", "9"), k("- (KP)", "-")}});
  rows.push_back(
      {{k("A", "A", "a"), k("S", "S", "s"), k("D", "D", "d"), k("F", "F", "f"), k("G", "G", "g"), k("H", "H", "h"),
        k("J", "J", "j"), k("K", "K", "k"), k("L", "L", "l"), k(";", ";", "+"), k("@", "@", "`"), k("\\", "\\", "|"),
        gap(0.5f), k("4 (KP)", "4"), k("5 (KP)", "5"), k("6 (KP)", "6"), k(", (KP)", ",")}});
  rows.push_back({{k("SHIFT (L)", "SHIFT", "", 2.0f, true, true), k("Z", "Z", "z"), k("X", "X", "x"), k("C", "C", "c"),
                   k("V", "V", "v"), k("B", "B", "b"), k("N", "N", "n"), k("M", "M", "m"), k(",", ",", "<"),
                   k(".", ".", ">"), k("/", "/", "?"), k("SHIFT (R)", "SHIFT", "", 2.0f, true, true), gap(0.5f),
                   k("1 (KP)", "1"), k("2 (KP)", "2"), k("3 (KP)", "3"), k("ENTER (KP)", "ENTER", "", 1.4f)}});
  rows.push_back({{k("CTRL", "CTRL", "", 1.5f, true, true), k("ALFA LOCK", "ALFA LOCK", "", 1.5f, true, true),
                   k("BREAK", "BREAK", "", 1.2f, true), k("SPACE", "SPACE", "", 5.0f),
                   k("LINE FEED", "LINE FEED", "", 1.5f), gap(0.5f), k("0 (KP)", "0"), k(". (KP)", ".")}});
  return rows;
}

std::vector<KeyboardRow> mt006_keyboard_rows() {
  const auto k = [](const char* name, const char* label) { return key_cap(name, label, "", 1.5f); };
  std::vector<KeyboardRow> rows;
  rows.push_back({{k("Hex 0", "0"), k("Hex 1", "1"), k("Hex 2", "2"), k("Hex 3 '", "3 '")}});
  rows.push_back({{k("Hex 4", "4"), k("Hex 5 O", "5 O"), k("Hex 6 C", "6 C"), k("Hex 7 R", "7 R")}});
  rows.push_back({{k("Hex 8 P", "8 P"), k("Hex 9 ESC", "9 ESC"), k("Hex A", "A"), k("Hex B L", "B L")}});
  rows.push_back({{k("Hex C M", "C M"), k("Hex D G", "D G"), k("Hex E S", "E S"), k("Hex F N", "F N")}});
  rows.push_back({{k("Hex SHIFT", "SHIFT"), k("Hex LF DEL", "LF DEL"), k("Hex CR SP", "CR SP")}});
  return rows;
}

std::map<std::string, std::string> default_bindings() {
  std::map<std::string, std::string> b{
      {"Key ESC", "Escape"},
      {"Key NEW PAGE", "`"},
      {"Key RUB OUT", "Backspace"},
      {"Key RETURN", "Return"},
      {"Key SPACE", "Space"},
      {"Key CTRL", "Left Ctrl"},
      {"Key ALFA LOCK", "CapsLock"},
      {"Key BREAK", "Delete"},
      {"Key LINE FEED", "End"},
      {"Key Up Arrow", "Tab"},
      {"Key SHIFT (L)", "Left Shift"},
      {"Key SHIFT (R)", "Right Shift"},
      {"Key :", "="},
      {"Key -", "-"},
      {"Key [", "["},
      {"Key ]", "]"},
      {"Key ;", ";"},
      {"Key @", "'"},
      {"Key \\", "\\"},
      {"Key ,", ","},
      {"Key .", "."},
      {"Key /", "/"},
      {"Key - (KP)", "Keypad -"},
      {"Key , (KP)", "Keypad +"},
      {"Key ENTER (KP)", "Keypad Enter"},
      {"Key . (KP)", "Keypad ."},
      // The MT006 hex keypad.
      {"Key Hex 0", "Keypad 0"},
      {"Key Hex 1", "Keypad 1"},
      {"Key Hex 2", "Keypad 2"},
      {"Key Hex 3 '", "Keypad 3"},
      {"Key Hex 4", "Keypad 4"},
      {"Key Hex 5 O", "Keypad 5"},
      {"Key Hex 6 C", "Keypad 6"},
      {"Key Hex 7 R", "Keypad 7"},
      {"Key Hex 8 P", "Keypad 8"},
      {"Key Hex 9 ESC", "Keypad 9"},
      {"Key Hex A", "A"},
      {"Key Hex B L", "B"},
      {"Key Hex C M", "C"},
      {"Key Hex D G", "D"},
      {"Key Hex E S", "E"},
      {"Key Hex F N", "F"},
      {"Key Hex SHIFT", "Left Shift"},
      {"Key Hex LF DEL", "Keypad ."},
      {"Key Hex CR SP", "Keypad Enter"},
  };
  for (char c = '0'; c <= '9'; ++c) {
    b[std::string("Key ") + c] = std::string(1, c);
    b[std::string("Key ") + c + " (KP)"] = std::string("Keypad ") + c;
  }
  for (const char letter : std::string_view("QWERTYUIOPASDFGHJKLZXCVBNM")) {
    b[std::string("Key ") + letter] = std::string(1, letter);
  }
  return b;
}

void Keyboard::reset(bool power) {
  if (power) {
    kbd_ascii_ = 0;
    caps_lock_ = true;
  }
  key_rows_.fill(0);
  keypad_rows_.fill(0);
  column_ = 0;
  last_row_ = 0;
  mask_ = 0;
  key_ = 0;
  repeat_ = 0;
  repeater_ = 0;
  for (int row = 0; row < 9; ++row) {
    previous_rows_[static_cast<std::size_t>(row)] = row_value(row);
  }
}

void Keyboard::set_matrix_key(int row, int bit, bool down) {
  if (kind_ == KeyboardKind::Mt009) {
    if (row < 0 || row >= 9 || bit < 0 || bit >= 8) {
      return;
    }
    if (row == 3 && bit == 7) {
      return; // ALFA LOCK is the caps lock latch, toggled by the core
    }
    auto& value = key_rows_[static_cast<std::size_t>(row)];
    const auto mask = static_cast<std::uint8_t>(1u << bit);
    value = down ? static_cast<std::uint8_t>(value | mask) : static_cast<std::uint8_t>(value & ~mask);
    return;
  }
  if (row < 0 || row >= 4 || bit < 0 || bit >= 5) {
    return;
  }
  auto& value = keypad_rows_[static_cast<std::size_t>(row)];
  const auto mask = static_cast<std::uint8_t>(1u << bit);
  value = down ? static_cast<std::uint8_t>(value | mask) : static_cast<std::uint8_t>(value & ~mask);
}

std::uint8_t Keyboard::row_value(int row) const {
  auto value = key_rows_[static_cast<std::size_t>(row)];
  if (row == 3 && caps_lock_) {
    value = static_cast<std::uint8_t>(value | 0x80);
  }
  return value;
}

bool Keyboard::scan() {
  if (kind_ != KeyboardKind::Mt009) {
    return false;
  }
  if (repeat_ != 0) {
    if (--repeat_ == 0) {
      repeater_ = 4;
    }
  } else if (repeater_ != 0) {
    repeat_ = repeater_;
  }

  int row = 9;
  std::uint8_t newvar = row_value(8);
  std::uint8_t changed = previous_rows_[static_cast<std::size_t>(--row)] ^ newvar;
  while (changed == 0 && row > 0) {
    newvar = row_value(row - 1);
    changed = previous_rows_[static_cast<std::size_t>(--row)] ^ newvar;
  }
  if (changed == 0) {
    --row;
  }
  bool strobed = false;
  if (row >= 0) {
    repeater_ = 0;
    mask_ = 0;
    key_ = 0;
    last_row_ = row;
    if ((newvar & changed) != 0) {
      // A key was pressed. The modifiers come from the previous scan's rows (MAME's m_keyrows).
      int modifier = 0;
      if ((previous_rows_[5] & 0x10) != 0 || (previous_rows_[6] & 0x80) != 0) {
        modifier |= 1;
      }
      if ((previous_rows_[3] & 0x40) != 0) {
        modifier |= 2;
      }
      if ((previous_rows_[3] & 0x80) != 0) {
        modifier |= 4;
      }
      mask_ = 0x01;
      for (int col = 0; col < 8; ++col) {
        if ((changed & mask_) != 0) {
          newvar = static_cast<std::uint8_t>(newvar & mask_);
          key_ = kKeyTable[modifier][row][col];
          break;
        }
        mask_ <<= 1;
      }
      if (key_ != 0) {
        repeater_ = 30;
        kbd_ascii_ = static_cast<std::uint8_t>(key_);
        strobed = true;
      } else if (row == 0 && changed == 0x04) {
        kbd_ascii_ = 0; // Ctrl-@ sends NUL
        strobed = true;
      }
      previous_rows_[static_cast<std::size_t>(row)] =
          static_cast<std::uint8_t>(previous_rows_[static_cast<std::size_t>(row)] | newvar);
    } else {
      previous_rows_[static_cast<std::size_t>(row)] = newvar;
    }
    repeat_ = repeater_;
  } else if (key_ != 0 && (previous_rows_[static_cast<std::size_t>(last_row_)] & mask_) != 0 && repeat_ == 0) {
    kbd_ascii_ = static_cast<std::uint8_t>(key_);
    strobed = true;
  }
  return strobed;
}

std::uint8_t Keyboard::read() const {
  if (kind_ == KeyboardKind::Mt009) {
    return static_cast<std::uint8_t>(kbd_ascii_ & 0x7F);
  }
  std::uint8_t data = 0;
  for (int col = 0; col < 4; ++col) {
    if ((column_ & (1u << col)) != 0) {
      data = static_cast<std::uint8_t>(data | keypad_rows_[static_cast<std::size_t>(col)]);
    }
  }
  return data;
}

void Keyboard::write(std::uint8_t value) {
  if (kind_ == KeyboardKind::Mt006) {
    column_ = static_cast<std::uint8_t>(value & 0x0F);
  }
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("Keyboard", 1, [&] {
    archive.sync("kbd_ascii", kbd_ascii_);
    archive.sync_array("previous_rows", std::span(previous_rows_));
    archive.sync_array("key_rows", std::span(key_rows_));
    archive.sync("last_row", last_row_);
    archive.sync("mask", mask_);
    archive.sync("key", key_);
    archive.sync("repeat", repeat_);
    archive.sync("repeater", repeater_);
    archive.sync("caps_lock", caps_lock_);
    archive.sync("column", column_);
    archive.sync_array("keypad_rows", std::span(keypad_rows_));
  });
}

} // namespace vitrine::cores::microtan

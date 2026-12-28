// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2003-2026 Ciaran Anscomb (read_matrix)
// Derived from: XRoar @ 0b5fe36a
//               src/keyboard.c (keyboard_read_matrix) and src/dkbd.c (the Dragon's matrix), GPL-3.0-or-later
// Modifications and the rest: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/dragon/keyboard.h"

#include <array>

namespace vitrine::cores::dragon {

namespace {

// XRoar's DSCAN codes are row * 8 + column on a Dragon.
constexpr std::array<Key, 56> kKeys = {{
    {"Key 0", 0, 0},     {"Key 1", 0, 1},     {"Key 2", 0, 2},      {"Key 3", 0, 3},
    {"Key 4", 0, 4},     {"Key 5", 0, 5},     {"Key 6", 0, 6},      {"Key 7", 0, 7},
    {"Key 8", 1, 0},     {"Key 9", 1, 1},     {"Key Colon", 1, 2},  {"Key SemiColon", 1, 3},
    {"Key Comma", 1, 4}, {"Key Minus", 1, 5}, {"Key Period", 1, 6}, {"Key Slash", 1, 7},
    {"Key At", 2, 0},    {"Key A", 2, 1},     {"Key B", 2, 2},      {"Key C", 2, 3},
    {"Key D", 2, 4},     {"Key E", 2, 5},     {"Key F", 2, 6},      {"Key G", 2, 7},
    {"Key H", 3, 0},     {"Key I", 3, 1},     {"Key J", 3, 2},      {"Key K", 3, 3},
    {"Key L", 3, 4},     {"Key M", 3, 5},     {"Key N", 3, 6},      {"Key O", 3, 7},
    {"Key P", 4, 0},     {"Key Q", 4, 1},     {"Key R", 4, 2},      {"Key S", 4, 3},
    {"Key T", 4, 4},     {"Key U", 4, 5},     {"Key V", 4, 6},      {"Key W", 4, 7},
    {"Key X", 5, 0},     {"Key Y", 5, 1},     {"Key Z", 5, 2},      {"Key Up", 5, 3},
    {"Key Down", 5, 4},  {"Key Left", 5, 5},  {"Key Right", 5, 6},  {"Key SPACE", 5, 7},
    {"Key ENTER", 6, 0}, {"Key CLEAR", 6, 1}, {"Key BREAK", 6, 2},  {"Key SHIFT", 6, 7},
    // (the last three of the 56 are unused crosspoints: no key)
    {nullptr, 6, 3},     {nullptr, 6, 4},     {nullptr, 6, 5},      {nullptr, 6, 6},
}};

// The CoCo 3 adds Alt, Ctrl, F1 and F2 to the matrix's row 6 (the columns the CoCo 1 and 2 leave unused).
constexpr std::array<Key, 4> kCoco3Keys = {{
    {"Key ALT", 6, 3}, {"Key CTRL", 6, 4}, {"Key F1", 6, 5}, {"Key F2", 6, 6},
}};

// Prologica's CP 400 Color II has four keys on the same crosspoints.
constexpr std::array<Key, 4> kCp400iiKeys = {{
    {"Key CTRL", 6, 3}, {"Key PA1", 6, 4}, {"Key PA2", 6, 5}, {"Key PA3", 6, 6},
}};

emu::KeyCap key(const char* control, std::string label, float width = 1.0f, std::string alt = {}) {
  emu::KeyCap k;
  k.control = control;
  k.label = std::move(label);
  k.alt = std::move(alt);
  k.width = width;
  return k;
}

} // namespace

std::span<const Key> keys() { return std::span(kKeys).first(52); }

std::span<const Key> coco3_keys() { return kCoco3Keys; }

std::span<const Key> cp400ii_keys() { return kCp400iiKeys; }

namespace {

// The Dragon 200-E's keyboard: the Dragon's matrix with Spanish legends. The key beside L is N with a tilde, and the
// semicolon has moved to the at sign's (what its BASIC's key table and character ROM make of them).
void label_spanish(std::vector<emu::KeyboardRow>& rows) {
  struct Legend {
    const char* control;
    const char* label;
    const char* alt;
  };
  static constexpr Legend kLegends[] = {
      {"Key 0", "0", "\xC3\x87"},                  // C cedilla
      {"Key SemiColon", "\xC3\x91", ""},           // N tilde
      {"Key At", ";", "+"},
      {"Key Down", "\xE2\x86\x93", "\xC2\xA1"},    // the inverted exclamation mark
      {"Key Right", "\xE2\x86\x92", "\xC2\xBF"},   // the inverted question mark
      {"Key CLEAR", "CLEAR", "@"},
      {"Key BREAK", "BREAK", "\xC3\xBC"},          // u diaeresis
      {"Key SPACE", "", "\xC2\xA7"},               // the section sign
  };
  for (auto& row : rows) {
    for (auto& cap : row.keys) {
      for (const auto& legend : kLegends) {
        if (cap.control == legend.control) {
          cap.label = legend.label;
          cap.alt = legend.alt;
        }
      }
    }
  }
}

} // namespace

std::vector<emu::KeyboardRow> keyboard_rows(KeyboardLook look) {
  // The Dragon 32's and 64's keyboard (the CoCo's has the same keys, its legends a little different).
  std::vector<emu::KeyboardRow> rows;
  rows.push_back({{key("Key 1", "1", 1, "!"), key("Key 2", "2", 1, "\""), key("Key 3", "3", 1, "#"),
                   key("Key 4", "4", 1, "$"), key("Key 5", "5", 1, "%"), key("Key 6", "6", 1, "&"),
                   key("Key 7", "7", 1, "'"), key("Key 8", "8", 1, "("), key("Key 9", "9", 1, ")"),
                   key("Key 0", "0"), key("Key Colon", ":", 1, "*"), key("Key Minus", "-", 1, "="),
                   key("Key BREAK", "BREAK", 1.5f)},
                  1.0f});
  rows.push_back({{key("Key Up", "\xE2\x86\x91"), key("Key Q", "Q"), key("Key W", "W"), key("Key E", "E"),
                   key("Key R", "R"), key("Key T", "T"), key("Key Y", "Y"), key("Key U", "U"), key("Key I", "I"),
                   key("Key O", "O"), key("Key P", "P"), key("Key At", "@"), key("Key Left", "\xE2\x86\x90"),
                   key("Key Right", "\xE2\x86\x92")},
                  0.0f});
  rows.push_back({{key("Key Down", "\xE2\x86\x93"), key("Key A", "A"), key("Key S", "S"), key("Key D", "D"),
                   key("Key F", "F"), key("Key G", "G"), key("Key H", "H"), key("Key J", "J"), key("Key K", "K"),
                   key("Key L", "L"), key("Key SemiColon", ";", 1, "+"), key("Key ENTER", "ENTER", 1.5f),
                   key("Key CLEAR", "CLEAR", 1.25f)},
                  0.25f});
  emu::KeyCap shift = key("Key SHIFT", "SHIFT", 1.75f);
  shift.sticky = true;
  rows.push_back({{shift, key("Key Z", "Z"), key("Key X", "X"), key("Key C", "C"), key("Key V", "V"),
                   key("Key B", "B"), key("Key N", "N"), key("Key M", "M"), key("Key Comma", ",", 1, "<"),
                   key("Key Period", ".", 1, ">"), key("Key Slash", "/", 1, "?"), shift},
                  0.5f});
  if (look == KeyboardLook::CP400II) {
    rows.push_back({{key("Key CTRL", "CTRL", 1.5f), key("Key PA1", "PA1"), key("Key SPACE", "", 6.0f),
                     key("Key PA2", "PA2"), key("Key PA3", "PA3")},
                    1.5f});
  } else if (look == KeyboardLook::CoCo3) {
    rows.push_back({{key("Key CTRL", "CTRL", 1.5f), key("Key ALT", "ALT", 1.5f), key("Key SPACE", "", 5.0f),
                     key("Key F1", "F1"), key("Key F2", "F2")},
                    0.5f});
  } else {
    rows.push_back({{key("Key SPACE", "", 8.0f)}, 3.0f});
  }
  if (look == KeyboardLook::Spanish) {
    label_spanish(rows);
  }
  return rows;
}

void read_matrix(const Matrix& m, MatrixState& s) {
  // ghosting: combine columns that share a pressed row, until the rows settle
  unsigned old;
  do {
    old = s.row_sink;
    for (int i = 0; i < 8; ++i) {
      if ((~s.row_sink & ~m.column[i] & 0xFFu) != 0) {
        s.col_sink = static_cast<std::uint8_t>(s.col_sink & ~(1u << i));
        s.row_sink = static_cast<std::uint8_t>(s.row_sink & m.column[i]);
      }
    }
  } while (old != s.row_sink);
  // likewise the rows
  do {
    old = s.col_sink;
    for (int i = 0; i < 7; ++i) {
      if ((~s.col_sink & ~m.row[i] & 0xFFu) != 0) {
        s.row_sink = static_cast<std::uint8_t>(s.row_sink & ~(1u << i));
        s.col_sink = static_cast<std::uint8_t>(s.col_sink & m.row[i]);
      }
    }
  } while (old != s.col_sink);
  // sink and source the lines connected directly
  for (int i = 0; i < 8; ++i) {
    if ((s.col_sink & (1u << i)) == 0) {
      s.row_sink = static_cast<std::uint8_t>(s.row_sink & m.column[i]);
    }
    if ((s.col_source & (1u << i)) != 0) {
      s.row_source = static_cast<std::uint8_t>(s.row_source | ~m.column[i]);
    }
  }
  for (int i = 0; i < 7; ++i) {
    if ((s.row_sink & (1u << i)) == 0) {
      s.col_sink = static_cast<std::uint8_t>(s.col_sink & m.row[i]);
    }
    if ((s.row_source & (1u << i)) != 0) {
      s.col_source = static_cast<std::uint8_t>(s.col_source | ~m.row[i]);
    }
  }
}

} // namespace vitrine::cores::dragon

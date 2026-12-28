// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Nathan Woods, Dirk Best, tim lindner
// Derived from: MAME @ db241df3f0
//               src/mame/trs/mc10.cpp (the MC-10, Alice and Alice 32/90 keyboard matrices and their key legends)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.

#include "cores/mc10/keyboard.h"

#include <array>
#include <map>
#include <string_view>

namespace vitrine::cores::mc10 {

namespace {

using emu::KeyCap;
using emu::KeyLegend;

struct KeySource {
  const char* control;
  int row, column;        // the MC-10's matrix
  int alice_row, alice_column;  // the Alice's (the same matrix with AZERTY's swaps)
  const char* main;
  const char* keyword;
  const char* shifted;
};

// MAME's mc10 and alice input ports: the MC-10's 48 keys and their legends; the Alice moves A/Q, W/Z, M/;/ and
// the slash (its AZERTY layout) and swaps the arrow legends on Q and A. MAME wires the Alice 32 and Alice 90
// with the same `alice` input ports (the same 48-key AZERTY matrix and legends).
constexpr std::array<KeySource, 48> kSources = {{
    {"Key At", 0, 0, 0, 0, "@", "INPUT", ""},
    {"Key H", 1, 0, 1, 0, "H", "THEN", ""},
    {"Key P", 2, 0, 2, 0, "P", "INKEY$", ""},
    {"Key X", 3, 0, 3, 0, "X", "SQN", ""},
    {"Key 0", 4, 0, 4, 0, "0", "", ""},
    {"Key 8", 5, 0, 5, 0, "8", "CLS", "("},
    {"Key CONTROL", 6, 0, 6, 0, "CONTROL", "", ""},
    {"Key A", 0, 1, 2, 1, "A", "\xE2\x86\x90", ""},
    {"Key I", 1, 1, 1, 1, "I", "NEXT", ""},
    {"Key Q", 2, 1, 0, 1, "Q", "L.DEL", ""},
    {"Key Y", 3, 1, 3, 1, "Y", "RESTORE", ""},
    {"Key 1", 4, 1, 4, 1, "1", "RUN", "!"},
    {"Key 9", 5, 1, 5, 1, "9", "PRINT", ")"},
    {"Key B", 0, 2, 0, 2, "B", "ABS", ""},
    {"Key J", 1, 2, 1, 2, "J", "GOTO", ""},
    {"Key R", 2, 2, 2, 2, "R", "RESET", ""},
    {"Key Z", 3, 2, 2, 7, "Z", "\xE2\x86\x93", ""},
    {"Key 2", 4, 2, 4, 2, "2", "CONT", "\""},
    {"Key Colon", 5, 2, 5, 2, ":", "END", "*"},
    {"Key BREAK", 6, 2, 6, 2, "BREAK", "", ""},
    {"Key C", 0, 3, 0, 3, "C", "INT", ""},
    {"Key K", 1, 3, 1, 3, "K", "SOUND", ""},
    {"Key S", 2, 3, 2, 3, "S", "\xE2\x86\x92", ""},
    {"Key 3", 4, 3, 4, 3, "3", "CSAVE", "#"},
    {"Key SemiColon", 5, 3, 5, 7, ";", "POKE", "+"},
    {"Key D", 0, 4, 0, 4, "D", "GOSUB", ""},
    {"Key L", 1, 4, 1, 4, "L", "PEEK", ""},
    {"Key T", 2, 4, 2, 4, "T", "READ", ""},
    {"Key 4", 4, 4, 4, 4, "4", "CLOAD", "$"},
    {"Key Comma", 5, 4, 5, 4, ",", "TAN", "<"},
    {"Key E", 0, 5, 0, 5, "E", "SET", ""},
    {"Key M", 1, 5, 5, 3, "M", "COS", ""},
    {"Key U", 2, 5, 2, 5, "U", "FOR", ""},
    {"Key 5", 4, 5, 4, 5, "5", "NEW", "%"},
    {"Key Minus", 5, 5, 5, 5, "-", "STOP", "="},
    {"Key F", 0, 6, 0, 6, "F", "RETURN", ""},
    {"Key N", 1, 6, 1, 6, "N", "SIN", ""},
    {"Key V", 2, 6, 2, 6, "V", "RND", ""},
    {"Key ENTER", 3, 6, 3, 6, "ENTER", "", ""},
    {"Key 6", 4, 6, 4, 6, "6", "LIST", "&"},
    {"Key Period", 5, 6, 5, 6, ".", "LOG", ">"},
    {"Key G", 0, 7, 0, 7, "G", "IF", ""},
    {"Key O", 1, 7, 1, 7, "O", "STEP", ""},
    {"Key W", 2, 7, 3, 2, "W", "\xE2\x86\x91", ""},
    {"Key SPACE", 3, 7, 3, 7, "SPACE", "", ""},
    {"Key 7", 4, 7, 4, 7, "7", "CLEAR", "'"},
    {"Key Slash", 5, 7, 1, 5, "/", "SQR", "?"},
    {"Key SHIFT", 6, 7, 6, 7, "SHIFT", "", ""},
}};

std::array<Key, 48> build_keys(bool alice) {
  std::array<Key, 48> out{};
  for (std::size_t i = 0; i < kSources.size(); ++i) {
    const auto& s = kSources[i];
    out[i] = Key{s.control, alice ? s.alice_row : s.row, alice ? s.alice_column : s.column, s.main, s.keyword,
                 s.shifted};
  }
  return out;
}

const std::array<Key, 48>& table(Model model) {
  static const std::array<Key, 48> mc10 = build_keys(false);
  static const std::array<Key, 48> alice = build_keys(true);
  return model == Model::Mc10 ? mc10 : alice;
}

const KeySource& source_of(const char* control) {
  for (const auto& s : kSources) {
    if (std::string_view(s.control) == control) {
      return s;
    }
  }
  static constexpr KeySource kNone{"", 0, 0, 0, 0, "", "", ""};
  return kNone;
}

KeyCap cap(Model model, const char* control, float width = 1.0f) {
  const auto& s = source_of(control);
  KeyCap k;
  k.control = control;
  k.label = s.main;
  k.width = width;
  k.legends.push_back({KeyLegend::Place::Main, s.main});
  if (*s.keyword != '\0') {
    k.legends.push_back({KeyLegend::Place::Top, s.keyword});
  }
  if (*s.shifted != '\0') {
    k.legends.push_back({KeyLegend::Place::TopRight, s.shifted});
  }
  if (std::string_view(control) == "Key SHIFT" || std::string_view(control) == "Key CONTROL") {
    k.modifier = true;
    k.sticky = true;
  } else if (std::string_view(control) == "Key BREAK" || std::string_view(control) == "Key ENTER") {
    k.modifier = true;
  }
  (void)model;
  return k;
}

} // namespace

std::span<const Key> keys(Model model) { return table(model); }

std::vector<emu::KeyboardRow> keyboard_rows(Model model) {
  const bool alice = model != Model::Mc10;
  std::vector<emu::KeyboardRow> rows(5);
  rows[0].keys = {cap(model, "Key 1"), cap(model, "Key 2"), cap(model, "Key 3"), cap(model, "Key 4"),
                  cap(model, "Key 5"), cap(model, "Key 6"), cap(model, "Key 7"), cap(model, "Key 8"),
                  cap(model, "Key 9"), cap(model, "Key 0"), cap(model, "Key Colon"), cap(model, "Key Minus")};
  if (alice) {
    rows[1].keys = {cap(model, "Key A"), cap(model, "Key Z"), cap(model, "Key E"), cap(model, "Key R"),
                    cap(model, "Key T"), cap(model, "Key Y"), cap(model, "Key U"), cap(model, "Key I"),
                    cap(model, "Key O"), cap(model, "Key P"), cap(model, "Key At")};
    rows[1].indent = 0.5f;
    rows[2].keys = {cap(model, "Key Q"), cap(model, "Key S"), cap(model, "Key D"), cap(model, "Key F"),
                    cap(model, "Key G"), cap(model, "Key H"), cap(model, "Key J"), cap(model, "Key K"),
                    cap(model, "Key L"), cap(model, "Key M"), cap(model, "Key ENTER", 1.5f)};
    rows[2].indent = 0.75f;
    rows[3].keys = {cap(model, "Key SHIFT", 1.5f), cap(model, "Key W"), cap(model, "Key X"), cap(model, "Key C"),
                    cap(model, "Key V"), cap(model, "Key B"), cap(model, "Key N"), cap(model, "Key Slash"),
                    cap(model, "Key Comma"), cap(model, "Key Period"), cap(model, "Key SemiColon")};
    rows[3].indent = 0.25f;
  } else {
    rows[1].keys = {cap(model, "Key Q"), cap(model, "Key W"), cap(model, "Key E"), cap(model, "Key R"),
                    cap(model, "Key T"), cap(model, "Key Y"), cap(model, "Key U"), cap(model, "Key I"),
                    cap(model, "Key O"), cap(model, "Key P"), cap(model, "Key At")};
    rows[1].indent = 0.5f;
    rows[2].keys = {cap(model, "Key A"), cap(model, "Key S"), cap(model, "Key D"), cap(model, "Key F"),
                    cap(model, "Key G"), cap(model, "Key H"), cap(model, "Key J"), cap(model, "Key K"),
                    cap(model, "Key L"), cap(model, "Key SemiColon"), cap(model, "Key ENTER", 1.5f)};
    rows[2].indent = 0.75f;
    rows[3].keys = {cap(model, "Key SHIFT", 1.5f), cap(model, "Key Z"), cap(model, "Key X"), cap(model, "Key C"),
                    cap(model, "Key V"), cap(model, "Key B"), cap(model, "Key N"), cap(model, "Key M"),
                    cap(model, "Key Comma"), cap(model, "Key Period"), cap(model, "Key Slash")};
    rows[3].indent = 0.25f;
  }
  rows[4].keys = {cap(model, "Key CONTROL", 1.5f), cap(model, "Key SPACE", 6.0f), cap(model, "Key BREAK", 1.5f)};
  rows[4].indent = 1.0f;
  return rows;
}

std::map<std::string, std::string> default_bindings() {
  std::map<std::string, std::string> b{
      {"Key At", "["},          {"Key Colon", "'"},       {"Key SemiColon", ";"},
      {"Key Comma", ","},       {"Key Minus", "-"},       {"Key Period", "."},
      {"Key Slash", "/"},       {"Key ENTER", "Return"},  {"Key SPACE", "Space"},
      {"Key SHIFT", "Left Shift, Right Shift"},
      {"Key CONTROL", "Left Ctrl, Right Ctrl"}, {"Key BREAK", "Escape"},
  };
  for (char c = '0'; c <= '9'; ++c) {
    b[std::string("Key ") + c] = std::string(1, c);
  }
  for (char c = 'A'; c <= 'Z'; ++c) {
    b[std::string("Key ") + c] = std::string(1, c);
  }
  return b;
}

} // namespace vitrine::cores::mc10

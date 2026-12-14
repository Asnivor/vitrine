// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/mc10/model.h"
#include "emu/services.h"

#include <map>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::mc10 {

// A key of the MC-10's or Alice's keyboard: its controller name, where it sits in the matrix (row: the
// keyboard's PA line 0-6, column: the PB line 0-7, as MAME's MC-10 input ports wire them), and the three
// legends printed on the keytop: the character itself, the BASIC keyword or control legend (typed with
// CONTROL), and the shifted symbol.
struct Key {
  const char* control;  // "Key A", "Key ENTER"
  int row;              // PA line (bit in the column port)
  int column;           // PB line (selected by the P1 strobe)
  const char* main;     // "A", "8", "@"
  const char* keyword;  // "THEN", "CLS", "←"; may be empty
  const char* shifted;  // "(", "*"; may be empty
};

[[nodiscard]] std::span<const Key> keys(Model model);

// The keyboard as it looks, for the on-screen keyboard: the real rows and keytops (the MC-10's BASIC
// keywords as legends; the Alice's AZERTY letters in the same places).
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(Model model);

// The keys' controller bindings on a PC keyboard (SDL key names), by the legend on the key.
[[nodiscard]] std::map<std::string, std::string> default_bindings();

} // namespace vitrine::cores::mc10

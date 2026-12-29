// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Paul Daniels
// Derived from: MAME @ db241df3f0 src/mame/philips/p2000t.cpp (the keyboard matrix rows, bits and key legends)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <vector>

namespace vitrine::cores::p2000t {

// One key of the P2000T/P2000M keyboard: its controller control name, its matrix row and bit (the
// machine scans ten active-low rows on ports &00-&09), and its printed legends.
struct Key {
  const char* control = "";
  int row = 0;   // keyboard matrix row 0-9 (port &00-&09)
  int bit = 0;   // bit 0-7 (low when pressed)
  const char* main = "";    // the main legend
  const char* alt = "";     // the shifted legend, if printed
  float width = 1.0f;       // in standard keys, for the on-screen keyboard
  bool modifier = false;    // drawn in the keyboard's second colour
};

// Every key, in the order the controller defines them.
[[nodiscard]] const std::vector<Key>& keys();

// The keyboard as the P2000T lays it out, row by row.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::p2000t

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <string_view>
#include <vector>

namespace vitrine::cores::zx {

// The Spectrum keyboards, key for key with their legends as printed, for the on-screen keyboard.
// Taken from photographs of each model. Every key presses one of the controller's keys (one
// controller serves every model), so any keyboard can be shown on any model.
enum class KeyboardModel {
  Rubber48,  // 16K and 48K: 40 rubber keys, legends on the case above and below them
  Plus,      // the Spectrum+ ("48K+") and the 128K: 58 black keys, legends on the keys
  Plus2,     // the grey +2: the same 58 keys, plain legends
  Plus3,     // the black +2A and +3: as the +2
  Timex2068, // the TC2068 and TS2068: 42 typewriter keys with a space bar, on a silver case
  Timex2048, // the TC2048: the same keys, cream on black, with the Spectrum's legends
  TK90X,     // the TK90X: the 48K's 40 keys, with UDG and TRACE
  TK95,      // the TK95: the Commodore Plus/4's case and full-travel keys
  Inves,     // the Inves Spectrum+: the Spectrum+'s 58 keys, their words in Spanish
  DidaktikGama, // the Gama: 40 full-travel keys, every legend on them
  DidaktikM, // the M and Kompakt: cream keys as the Gama's, with cursor keys and RESET at the right
  Hobbit,    // the Hobbit: Latin and Cyrillic, the Spectrum's words on keys of their own, a pad of symbols
  AtmPc,     // the ATM Turbo 2 and 2+: the PC's keyboard they were used with
  Elwro,     // the Elwro 800 Junior: 74 black keys, the Polish letters among them
  PevmByte,  // the Byte: 65 keys, Cyrillic large and Latin small
  ProfiPc,   // the Profi: a PC XT's keyboard, whose Shift is Symbol Shift and Ctrl Caps Shift
};

[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(KeyboardModel keyboard);
// The frontend's look for it (emu::KeyboardStyle::shape).
[[nodiscard]] std::string_view keyboard_shape(KeyboardModel keyboard);

} // namespace vitrine::cores::zx

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <vector>

namespace vitrine::cores::vg5000 {

// One key of the VG-5000's 63-key AZERTY keyboard: its controller button, the port (0x80-0x87) and bit the ROM
// reads it on, and its legends. The ROM scans eight active-low bytes at ports 0x80-0x87; the DELTA key is not in
// that matrix (it pulses the Z80's NMI directly, MAME's direct input). The legends are the key's main character,
// its shifted symbol, its accented character (CTRL with the number keys) and its BASIC keyword on the CTRL layer.
struct Key {
  const char* control;
  int port = 0;    // 0x80..0x87 (0 for the direct DELTA key)
  int bit = 0;     // 0..7
  const char* main = "";
  const char* symbol = "";
  const char* accent = "";
  const char* keyword = "";
  float width = 1.0f;
  bool modifier = false;
  bool direct = false;  // the DELTA key: NMI, not in the scanned matrix
};

// The keys, in the order of MAME's vg5k input ports (their ports and bits).
[[nodiscard]] const std::vector<Key>& keys();

// The keyboard as the machine lays it out, row by row, for the on-screen keyboard: the physical AZERTY rows with
// the machine's own legends, the keywords above the keys.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::vg5000

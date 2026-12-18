// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::adam {

// One key of the Adam keyboard: its controller name, its place in the 13-row by 8-column matrix the
// keyboard's 6801 scans (MAME's adamnet/kb.cpp Y lines and X bits) and the legends printed on the keytop.
struct Key {
  const char* control;
  int y;   // Y line 0-12 (P3's low 8 bits and P4's low 5)
  int bit; // X bit 0-7
  const char* main;
  const char* alt; // the shifted legend, if any
};

[[nodiscard]] std::span<const Key> keys();
// The matrix rows active low for the keys pressed this frame: rows[y] bit x clear when the key is down.
void scan(const emu::InputFrame& input, const std::array<std::size_t, 74>& buttons, std::array<std::uint8_t, 13>& rows);
// The on-screen keyboard in the machine's rows (top SmartKey row first).
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();
[[nodiscard]] std::map<std::string, std::string> default_bindings();

} // namespace vitrine::cores::adam

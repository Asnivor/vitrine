// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::trs80 {

// One key of the TRS-80's keyboard matrix. A physical key closes one contact, except the arrow keys,
// whose second contact (the shifted-arrow row) closes with them, as the same key is wired to both
// rows of the scan.
struct Key {
  const char* control;  // the controller button
  std::uint8_t row;     // the scan row: the address bit that selects it (&3800 + bit)
  std::uint8_t bit;     // the bit it grounds in the row's byte
  std::uint8_t row2 = 0xFF;  // a second contact, or 0xFF
  std::uint8_t bit2 = 0;
};

// Every key of the Model I's 53-key keyboard. The Model III reads the same matrix, with CTRL, CAPS and
// its numeric keypad's keys (which are wired in parallel with the main keyboard's) on row 7.
[[nodiscard]] std::span<const Key> keys();

// The keys the Model 4 adds, on row 7: its right SHIFT (a contact of its own), CTRL, CAPS and F1 to F3.
[[nodiscard]] std::span<const Key> model4_keys();

// The on-screen keyboard: the Model I's alphabetical key rows, and for the Model III the numeric
// keypad beside them. The keys carry the machine's own legends (ENTER, CLEAR, BREAK, the arrows).
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(bool model_iii);
// The Model 4's 70 keys.
[[nodiscard]] std::vector<emu::KeyboardRow> model4_keyboard_rows();

// The Video Genie family's keys: the Model I's matrix, its arrows on one contact each; the Genie II (`numeric`) adds
// F1 to F4 on row 3, and a keypad wired in parallel with the main keys.
[[nodiscard]] std::span<const Key> genie_keys(bool numeric);
// Its keyboards: the Video Genie's from late 1980 (ESC, CTRL, BACK SPACE and TAB where the Model I has its arrows), the
// Genie I's, and the Genie II's with F1 to F4 and the keypad.
enum class GenieKeyboard { VideoGenie, GenieI, GenieII };
[[nodiscard]] std::vector<emu::KeyboardRow> genie_keyboard_rows(GenieKeyboard keyboard);

// The LNW80's 74 keys: the Model I's matrix, its arrows on one contact each, with F1, F2, the underscore and CONTROL,
// and a keypad in parallel with the main keys.
[[nodiscard]] std::span<const Key> lnw80_keys();
[[nodiscard]] std::vector<emu::KeyboardRow> lnw80_keyboard_rows();

// The Aster CT-80's keyboard: the Model I's matrix with [, \, ], ^ and _ on the rest of row 3, and ESC, CTRL and F1 to
// F4 on row 7. SHIFT LOCK, which holds SHIFT for the letters, is the core's (Key Shift Lock).
[[nodiscard]] std::span<const Key> aster_keys();
[[nodiscard]] std::vector<emu::KeyboardRow> aster_keyboard_rows();

// The Meritum's 55 keys: the Model I's matrix with CTRL on row 7. The NMI key is the core's (Key NMI).
[[nodiscard]] std::span<const Key> meritum_keys();
[[nodiscard]] std::vector<emu::KeyboardRow> meritum_keyboard_rows();

} // namespace vitrine::cores::trs80

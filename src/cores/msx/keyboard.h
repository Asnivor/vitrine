// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <vector>

namespace vitrine::cores::msx {

// The MSX keyboard's 11 x 8 matrix, the standard's (the MSX Technical Data Book; the same on every MSX, only the
// legends differ): kMatrix[row][bit] is the control a key presses. The PPI's port C (bits 0-3) picks the row and
// port B reads its eight keys, active low. Rows 9 and 10 are the numeric keypad, which not every machine has.
// The names follow the international layout's legends; on a Japanese (JIS) keyboard the same keys say other things
// (keyboard_rows shows them), and "Key Code" is KANA.
inline constexpr std::array<std::array<const char*, 8>, 11> kMatrix = {{
    {"Key 0", "Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7"},
    {"Key 8", "Key 9", "Key Minus", "Key Equals", "Key Backslash", "Key Left Bracket", "Key Right Bracket",
     "Key Semicolon"},
    {"Key Quote", "Key Backquote", "Key Comma", "Key Period", "Key Slash", "Key Dead", "Key A", "Key B"},
    {"Key C", "Key D", "Key E", "Key F", "Key G", "Key H", "Key I", "Key J"},
    {"Key K", "Key L", "Key M", "Key N", "Key O", "Key P", "Key Q", "Key R"},
    {"Key S", "Key T", "Key U", "Key V", "Key W", "Key X", "Key Y", "Key Z"},
    {"Key Shift", "Key Ctrl", "Key Graph", "Key Caps", "Key Code", "Key F1", "Key F2", "Key F3"},
    {"Key F4", "Key F5", "Key Esc", "Key Tab", "Key Stop", "Key BS", "Key Select", "Key Return"},
    {"Key Space", "Key Home", "Key Ins", "Key Del", "Key Left", "Key Up", "Key Down", "Key Right"},
    {"Key Pad *", "Key Pad +", "Key Pad /", "Key Pad 0", "Key Pad 1", "Key Pad 2", "Key Pad 3", "Key Pad 4"},
    {"Key Pad 5", "Key Pad 6", "Key Pad 7", "Key Pad 8", "Key Pad 9", "Key Pad -", "Key Pad ,", "Key Pad ."},
}};

// Which legends the keys carry: the international (and UK) layout, or the Japanese JIS one.
enum class Layout { International, Japanese };

// The keyboard as it looks (the function keys over the main block, the cursor keys to the right), for the on-screen
// keyboard. pause: with the MSX turbo R's PAUSE key.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(Layout layout, bool pause = false);

} // namespace vitrine::cores::msx

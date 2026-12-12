// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/atari800/machine.h"
#include "emu/services.h"

#include <string>
#include <vector>

namespace vitrine::cores::atari800 {

// The keyboard as printed, for the on-screen keyboard: the main block of the 400/800 and XL/XE (the same layout:
// the shifted symbol above each key's own legend, the control-key arrows on - = + *), and the console keys to its
// right (START, SELECT, OPTION and RESET; HELP on the XL/XE; F1-F4 on the 1200XL). The controls are keyboard.h's.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(Model model);
// Its look: "atari400", "atari800", "atari1200xl", "atarixl" or "atarixe".
[[nodiscard]] std::string keyboard_shape(Model model);

}  // namespace vitrine::cores::atari800

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::amiga {

// One key of the Amiga keyboard: its control name ("Key A"), its raw key code (the code the keyboard's 6570 sends
// through CIA-A's serial port; Amiga Hardware Reference Manual, appendix H) and its legend.
struct AmigaKey {
  const char* control;
  std::uint8_t raw_code;
  const char* legend;
};

// Every key of the A500/A2000 keyboard (the USA layout's legends; the two international keys are included).
[[nodiscard]] std::span<const AmigaKey> keys();

// The on-screen keyboard: the A500's rows, key for key.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout();

// The PC keyboard's default bindings.
[[nodiscard]] std::map<std::string, std::string> default_bindings();

} // namespace vitrine::cores::amiga

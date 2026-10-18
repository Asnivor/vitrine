// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::bbc {

// A key of the BBC's keyboard: its controller button and where it is in the matrix ((row << 4) |
// column), or -1 for BREAK (wired to reset, not the matrix).
struct Key {
  const char* control;
  int code;
  bool master_only = false;  // the Master's numeric keypad
};

// Every key, in the controller's order.
[[nodiscard]] std::span<const Key> keys();

// The on-screen keyboard: the Model B's (UK), red function keys and all; the Master's adds its keypad.
// `shape`: "bbc", "master" or "compact".
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(const std::string& shape);

} // namespace vitrine::cores::bbc

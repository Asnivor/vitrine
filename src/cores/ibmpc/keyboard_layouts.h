// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::ibmpc {

// The keyboards, by their number of keys: the PC's and XT's, the PCjr's, the ES-1840's with Cyrillic letters, the Tandy 1000's, the Amstrads', the AT's
// and the enhanced one that came after it. The Olivetti M24's has the PC's keys.
enum class KeyboardKind : std::uint8_t { kPc83, kJr62, kTandy90, kAmstrad85, kAt84, kEnhanced101, kM24, kPcw16, kEs92, kIskra };

// Keys with codes of more than a byte: those that send E0h first, and three that are special cases.
inline constexpr int kExtendedKey = 0x100;
inline constexpr int kPrintScreenKey = 0x137;
inline constexpr int kPauseKey = 0x145;
inline constexpr int kSysRqKey = 0x54;

// A key: its scan code and where it is. A code of 0 is a gap.
struct Key {
  int code;
  int row;
  const char* name;
  const char* legend;
  const char* shifted;
  const char* host;
  float width;
  bool grey;
};

struct KeyboardKeys {
  std::span<const Key> keys;
  std::size_t rows;
};

[[nodiscard]] KeyboardKeys keyboard_keys(KeyboardKind kind);
[[nodiscard]] std::string key_control(const Key& key);
// For the on-screen keyboard.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows(KeyboardKind kind);

} // namespace vitrine::cores::ibmpc

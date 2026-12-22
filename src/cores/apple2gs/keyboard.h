// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::apple2gs {

// The Apple Desktop Bus Keyboard that came with the machine (A9M0330).
struct Key {
  const char* name;
  std::uint8_t code; // what it sends on the bus
  const char* legend;
  const char* shifted; // the second legend, or empty
  const char* binding; // the host's key
  float width = 1.0f;
};

[[nodiscard]] std::span<const Key> keys();
[[nodiscard]] std::string control_name(const Key& key);
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();
void add_key_bindings(std::map<std::string, std::string>& bindings);

inline constexpr std::uint8_t kCapsLockCode = 0x39;
inline constexpr std::uint8_t kControlCode = 0x36;
inline constexpr std::uint8_t kOpenAppleCode = 0x37;
inline constexpr std::uint8_t kShiftCode = 0x38;
inline constexpr std::uint8_t kOptionCode = 0x3A;
[[nodiscard]] bool is_modifier(std::uint8_t code);

} // namespace vitrine::cores::apple2gs

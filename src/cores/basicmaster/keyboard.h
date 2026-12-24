// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <vector>

namespace vitrine::cores::basicmaster {

// The keys: thirteen lines of four contacts, and five keys with wires of their own (their line is -1).
[[nodiscard]] const std::vector<MatrixRow>& keyboard_rows();

inline constexpr const char* kAlphabetKey = "Key Alphanumeric";
inline constexpr const char* kShiftKey = "Key Shift";
inline constexpr const char* kKanaShiftKey = "Key Kana Shift";
inline constexpr const char* kKanaKey = "Key Kana";
inline constexpr const char* kBreakKey = "Key Break";

} // namespace vitrine::cores::basicmaster

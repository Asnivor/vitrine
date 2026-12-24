// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vitrine::cores::jr200 {

// The JR-200's keys as they lie on it. How they are wired to the keyboard's own processor isn't known: the lines here
// are those of key_codes(). The JR-200U has no kana key.
[[nodiscard]] const std::vector<MatrixRow>& keyboard_rows(bool export_model);

inline constexpr std::size_t kKeyLines = 8;
inline constexpr std::size_t kKeysPerLine = 8;

// The last line has the keys that change what the others send.
inline constexpr std::size_t kModifierLine = 7;
inline constexpr std::uint32_t kGraphOff = 1u << 1;
inline constexpr std::uint32_t kGraphOn = 1u << 2;
inline constexpr std::uint32_t kKana = 1u << 3;
inline constexpr std::uint32_t kControl = 1u << 4;
inline constexpr std::uint32_t kShift = 1u << 5;

// What a key sends in each of the keyboard's modes, and the BASIC word that it types with CTRL.
struct KeyCodes {
  std::uint8_t plain = 0;
  std::uint8_t shifted = 0;
  std::uint8_t graph = 0;
  std::uint8_t graph_shifted = 0;
  std::uint8_t kana = 0;
  std::uint8_t kana_shifted = 0;
  std::string_view word;
};
[[nodiscard]] const KeyCodes& key_codes(std::size_t line, std::size_t bit);

} // namespace vitrine::cores::jr200

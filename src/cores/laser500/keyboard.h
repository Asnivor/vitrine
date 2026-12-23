// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::cores::laser500 {

inline constexpr std::size_t kKeyLines = 12; // eight and the Laser 500's four more
inline constexpr std::size_t kLanguageLine = 5;

// The keys of the Laser 500 and 700, or the fewer of the 350.
[[nodiscard]] std::vector<MatrixRow> keyboard_rows(bool laser350);

// The two contacts of line 5 which say how the keys are marked; the ROM reads its table by them.
[[nodiscard]] std::uint8_t language_contacts(const std::string& language);
// And where that language's characters start in their ROM.
[[nodiscard]] std::size_t font_page(const std::string& language);

} // namespace vitrine::cores::laser500

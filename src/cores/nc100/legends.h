// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>

namespace vitrine::cores::nc100 {

enum class Country : std::uint8_t { British, German, Danish, Swedish, French, Italian };

// What a key of another country's machine says where it differs from the British one. The shifted legend is followed by
// the one typed with Symbol. The key is named by its contact on the NC100, the only one of the two sold abroad.
struct Legend {
  int line;
  int bit;
  const char* label;
  const char* shifted;
};

[[nodiscard]] std::span<const Legend> legends(Country country);

} // namespace vitrine::cores::nc100

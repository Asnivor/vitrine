// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>

namespace vitrine::cores::z88 {

enum class Country : std::uint8_t { British, German, French, Spanish, Italian, Swedish, Norwegian, Swiss, Turkish };

// What a key of another country's machine says where it differs from the British one. The third legend is the one typed
// with the square key. Swedish is also the Finnish keyboard, Norwegian the Danish.
struct Legend {
  int line;
  int bit;
  const char* label;
  const char* shifted;
  const char* third;
};

[[nodiscard]] std::span<const Legend> legends(Country country);

} // namespace vitrine::cores::z88

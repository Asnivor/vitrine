// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// The least and the greatest of a few values. std::min and std::max do the same for a list in braces, but MSVC's make a
// call into the runtime library of it, which is dear where a machine asks for its next event a million times a second.

#pragma once

#include <type_traits>

namespace vitrine {

template <class T, class... Rest>
[[nodiscard]] constexpr T least(T first, Rest... rest) {
  static_assert((std::is_same_v<T, Rest> && ...), "all of one type");
  ((first = rest < first ? rest : first), ...);
  return first;
}

template <class T, class... Rest>
[[nodiscard]] constexpr T greatest(T first, Rest... rest) {
  static_assert((std::is_same_v<T, Rest> && ...), "all of one type");
  ((first = first < rest ? rest : first), ...);
  return first;
}

} // namespace vitrine

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Four numbers that the host works on at once, each as if it were alone: to the bit what `float` gives.

#pragma once

#include <array>
#include <cstdint>
#include <cstring>

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

namespace vitrine::devices {

#if defined(_MSC_VER) && !defined(__clang__) && defined(_M_X64)

struct Four {
  __m128 all;

  [[nodiscard]] static Four of(float value) { return {_mm_set1_ps(value)}; }
  [[nodiscard]] static Four of(float a, float b, float c, float d) { return {_mm_setr_ps(a, b, c, d)}; }
  [[nodiscard]] static Four load(const float* from) { return {_mm_loadu_ps(from)}; }
  void store(float* to) const { _mm_storeu_ps(to, all); }
  friend Four operator+(Four a, Four b) { return {_mm_add_ps(a.all, b.all)}; }
  friend Four operator-(Four a, Four b) { return {_mm_sub_ps(a.all, b.all)}; }
  friend Four operator*(Four a, Four b) { return {_mm_mul_ps(a.all, b.all)}; }
  friend Four operator/(Four a, Four b) { return {_mm_div_ps(a.all, b.all)}; }
  // Between 0 and 1.
  [[nodiscard]] Four limited() const { return {_mm_min_ps(_mm_max_ps(all, _mm_setzero_ps()), _mm_set1_ps(1.0F))}; }
  // Without what comes after the point.
  void store_whole(std::int32_t* to) const { _mm_storeu_si128(reinterpret_cast<__m128i*>(to), _mm_cvttps_epi32(all)); }
  // The last one first, then the others.
  [[nodiscard]] Four rotated() const { return {_mm_shuffle_ps(all, all, _MM_SHUFFLE(2, 1, 0, 3))}; }
  [[nodiscard]] Four with_first_of(Four other) const { return {_mm_move_ss(all, other.all)}; }
};

#elif defined(__GNUC__)

struct Four {
  using All = float __attribute__((vector_size(16)));
  using Whole = std::int32_t __attribute__((vector_size(16)));
  All all;

  [[nodiscard]] static Four of(float value) { return {All{value, value, value, value}}; }
  [[nodiscard]] static Four of(float a, float b, float c, float d) { return {All{a, b, c, d}}; }
  [[nodiscard]] static Four load(const float* from) {
    Four result;
    std::memcpy(&result.all, from, sizeof(All));
    return result;
  }
  void store(float* to) const { std::memcpy(to, &all, sizeof(All)); }
  friend Four operator+(Four a, Four b) { return {a.all + b.all}; }
  friend Four operator-(Four a, Four b) { return {a.all - b.all}; }
  friend Four operator*(Four a, Four b) { return {a.all * b.all}; }
  friend Four operator/(Four a, Four b) { return {a.all / b.all}; }
  [[nodiscard]] Four limited() const {
    const All none{}, one{1.0F, 1.0F, 1.0F, 1.0F};
    const All above = all > none ? all : none;
    return {above < one ? above : one};
  }
  void store_whole(std::int32_t* to) const {
    const Whole whole = __builtin_convertvector(all, Whole);
    std::memcpy(to, &whole, sizeof(Whole));
  }
  [[nodiscard]] Four rotated() const { return {__builtin_shufflevector(all, all, 3, 0, 1, 2)}; }
  [[nodiscard]] Four with_first_of(Four other) const { return {__builtin_shufflevector(all, other.all, 4, 1, 2, 3)}; }
};

#else

struct Four {
  std::array<float, 4> all;

  template <class Make>
  [[nodiscard]] static Four each(Make&& make) {
    return {{make(0), make(1), make(2), make(3)}};
  }
  [[nodiscard]] static Four of(float value) { return {{value, value, value, value}}; }
  [[nodiscard]] static Four of(float a, float b, float c, float d) { return {{a, b, c, d}}; }
  [[nodiscard]] static Four load(const float* from) { return {{from[0], from[1], from[2], from[3]}}; }
  void store(float* to) const { std::memcpy(to, all.data(), sizeof(all)); }
  friend Four operator+(Four a, Four b) {
    return each([&](std::size_t at) { return a.all[at] + b.all[at]; });
  }
  friend Four operator-(Four a, Four b) {
    return each([&](std::size_t at) { return a.all[at] - b.all[at]; });
  }
  friend Four operator*(Four a, Four b) {
    return each([&](std::size_t at) { return a.all[at] * b.all[at]; });
  }
  friend Four operator/(Four a, Four b) {
    return each([&](std::size_t at) { return a.all[at] / b.all[at]; });
  }
  [[nodiscard]] Four limited() const {
    return each([&](std::size_t at) { return all[at] < 0.0F ? 0.0F : all[at] > 1.0F ? 1.0F : all[at]; });
  }
  void store_whole(std::int32_t* to) const {
    for (std::size_t at = 0; at < 4; ++at) {
      to[at] = static_cast<std::int32_t>(all[at]);
    }
  }
  [[nodiscard]] Four rotated() const { return {{all[3], all[0], all[1], all[2]}}; }
  [[nodiscard]] Four with_first_of(Four other) const { return {{other.all[0], all[1], all[2], all[3]}}; }
};

#endif

} // namespace vitrine::devices

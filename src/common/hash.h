// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace vitrine {

// 64-bit FNV-1a. Fast enough for per-frame video/audio fingerprints in run records and golden
// tests, and trivially reproducible in any language (the BizHawk-side test harness uses the same algorithm).
// Not for security or content identity; use SHA-1 for firmware and media.
class Fnv1a64 {
public:
  static constexpr std::uint64_t kOffsetBasis = 0xcbf29ce484222325ull;
  static constexpr std::uint64_t kPrime = 0x100000001b3ull;

  void update(std::span<const std::byte> data);
  [[nodiscard]] std::uint64_t value() const { return state_; }

private:
  std::uint64_t state_ = kOffsetBasis;
};

[[nodiscard]] std::uint64_t fnv1a64(std::span<const std::byte> data);

// Lower-case, zero-padded, 16 hex digits.
[[nodiscard]] std::string to_hex(std::uint64_t value);

} // namespace vitrine

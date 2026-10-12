// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/hash.h"

#include <format>

namespace vitrine {

void Fnv1a64::update(std::span<const std::byte> data) {
  std::uint64_t h = state_;
  for (const std::byte b : data) {
    h ^= static_cast<std::uint64_t>(b);
    h *= kPrime;
  }
  state_ = h;
}

std::uint64_t fnv1a64(std::span<const std::byte> data) {
  Fnv1a64 h;
  h.update(data);
  return h.value();
}

std::string to_hex(std::uint64_t value) { return std::format("{:016x}", value); }

} // namespace vitrine

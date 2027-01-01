// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/hash_blocks.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace vitrine {

// Lower-case hex SHA-256 (FIPS 180-4) of `data`: for checking a downloaded program against the digest published for it.
class Sha256 {
public:
  void update(std::span<const std::byte> data);
  [[nodiscard]] std::array<std::uint8_t, 32> digest(); // finalises; the object is then spent

private:
  std::array<std::uint32_t, 8> hash_{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  HashBlocks blocks_;
};

[[nodiscard]] std::string sha256_hex(std::span<const std::byte> data);

} // namespace vitrine

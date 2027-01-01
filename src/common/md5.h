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

// Lower-case hex MD5 (RFC 1321) of `data`. Only for looking media up in databases that key them by
// MD5 (ZXDB / ZXInfo, TOSEC); identity within Vitrine is SHA-1. Not for security.
class Md5 {
public:
  void update(std::span<const std::byte> data);
  [[nodiscard]] std::array<std::uint8_t, 16> digest(); // finalises; the object is then spent

private:
  void block(const std::uint8_t* bytes);

  std::array<std::uint32_t, 4> state_{0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
  HashBlocks blocks_;
};

[[nodiscard]] std::string md5_hex(std::span<const std::byte> data);

} // namespace vitrine

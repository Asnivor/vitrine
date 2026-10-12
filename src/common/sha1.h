// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace vitrine {

// SHA-1 (FIPS 180-4), for content identity: firmware and media are recognised by SHA-1, as in
// BizHawk's FirmwareDatabase and movie headers. Not for security.
class Sha1 {
public:
  Sha1();
  void update(std::span<const std::byte> data);
  [[nodiscard]] std::array<std::uint8_t, 20> digest();  // finalises; the object is then spent

private:
  void block(const std::uint8_t* p);

  std::array<std::uint32_t, 5> h_;
  std::array<std::uint8_t, 64> buffer_{};
  std::size_t buffered_ = 0;
  std::uint64_t length_ = 0;  // bytes
};

// Lower-case hex SHA-1 of `data`.
[[nodiscard]] std::string sha1_hex(std::span<const std::byte> data);

} // namespace vitrine

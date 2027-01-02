// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/n64/n64_header.h"

#include <catch2/catch_test_macros.hpp>

#include <array>

namespace vitrine::devices {

TEST_CASE("Nintendo 64 header probes the PI word before reading the country", "[n64][media]") {
  std::array<std::uint8_t, 64> image{};
  CHECK_FALSE(n64_header(image).valid());
  constexpr std::array<std::uint8_t, 4> kPi{0x80, 0x37, 0x12, 0x40};
  for (unsigned mask : {0u, 1u, 3u}) {
    image.fill(0);
    for (std::size_t i = 0; i < kPi.size(); ++i) {
      image[i ^ mask] = kPi[i];
    }
    CHECK_FALSE(n64_header(std::span(image).first(3)).valid());
    CHECK(n64_header(std::span(image).first(4)).byte_mask == static_cast<int>(mask));
    image[0x3e ^ mask] = 'P';
    CHECK(n64_header(image).pal());
    image[0x3e ^ mask] = 'J';
    CHECK_FALSE(n64_header(image).pal());
    CHECK(n64_header(image).country == 'J');
  }
}

} // namespace vitrine::devices

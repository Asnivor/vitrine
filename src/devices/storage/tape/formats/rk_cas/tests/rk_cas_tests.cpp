// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

namespace {

using namespace vitrine::devices;

std::int64_t total_periods(const TapeBlock& block) {
  std::int64_t total = 0;
  for (const int period : block.periods) {
    total += period;
  }
  return total;
}

// The first half-bit of the header is a 0: low for `samples` samples, then high.
void check_first_bit(const TapeBlock& block, int samples) {
  REQUIRE(block.periods.size() >= 2);
  CHECK(block.levels[0] == 0);
  CHECK(block.levels[1] == 1);
  const std::int64_t total = static_cast<std::int64_t>(samples) * 3500000LL;
  const int expected_low = static_cast<int>(total / 44000);
  const std::int64_t remainder = total % 44000;
  const int expected_high = static_cast<int>((remainder + total) / 44000);
  CHECK(block.periods[0] == expected_low);
  CHECK(block.periods[1] == expected_high);
}

} // namespace

TEST_CASE("RK tape: header, sync byte and data in MSB-first half-bits", "[rk_cas]") {
  const std::vector<std::uint8_t> image = {0x01};
  const auto blocks = read_rk_cas(image, RkFormat::Rk20);
  REQUIRE(blocks.size() == 1);
  const auto& block = blocks[0];
  CHECK(block.data == image);
  check_first_bit(block, 20);
  // 256 header bytes + the &E6 sync byte + 1 data byte, 16 half-bit runs each at 20 samples.
  const std::int64_t samples = (256 + 1 + 1) * 8 * 2 * 20;
  const std::int64_t expected = samples * 3500000LL / 44000;
  CHECK(total_periods(block) == expected);
  // The header's last bit is a 0 (low, then high) and the sync byte 0xE6 starts with a 1 (high, then
  // low): the two high halves join into one high period of twice the length.
  const std::int64_t header_end = (256 * 8 * 2 * 20) * 3500000LL / 44000;
  std::int64_t at = 0;
  std::size_t index = 0;
  while (index + 1 < block.periods.size() && at + block.periods[index] < header_end) {
    at += block.periods[index++];
  }
  REQUIRE(index < block.periods.size());
  CHECK(block.levels[index] == 1);
  CHECK(block.periods[index] >= (2 * 20 * 3500000LL / 44000) - 2);
}

TEST_CASE("RK tape: GAM has no sync byte and the RKM/RK8 half-bits are longer", "[rk_cas]") {
  const std::vector<std::uint8_t> image = {0xAA, 0x55};
  const auto gam = read_rk_cas(image, RkFormat::Gam);
  REQUIRE(gam.size() == 1);
  check_first_bit(gam[0], 20);
  const std::int64_t gam_samples = (256 + 2) * 8 * 2 * 20;
  CHECK(total_periods(gam[0]) == gam_samples * 3500000LL / 44000);

  const auto rkm = read_rk_cas(image, RkFormat::Rk22);
  check_first_bit(rkm[0], 22);
  const std::int64_t rkm_samples = (256 + 1 + 2) * 8 * 2 * 22;
  CHECK(total_periods(rkm[0]) == rkm_samples * 3500000LL / 44000);

  const auto rk14 = read_rk_cas(image, RkFormat::Rk14);
  const auto rk10 = read_rk_cas(image, RkFormat::Rk10);
  CHECK(rk14[0].periods.size() == rk10[0].periods.size());
  CHECK(rk14[0].periods[1] > rk10[0].periods[1]);
  const auto rk8 = read_rk_cas(image, RkFormat::Rk60);
  check_first_bit(rk8[0], 60);
  const std::int64_t rk8_samples = (256 + 1 + 2) * 8 * 2 * 60;
  CHECK(total_periods(rk8[0]) == rk8_samples * 3500000LL / 44000);
}

TEST_CASE("RK tape: an empty image is rejected", "[rk_cas]") {
  CHECK_THROWS_AS(read_rk_cas({}, RkFormat::Rk20), TapeFormatError);
}

TEST_CASE("RK tape: every leading cut gives a bounded block or is rejected", "[rk_cas][damage]") {
  std::vector<std::uint8_t> image;
  for (std::size_t index = 0; index < 300; ++index) {
    image.push_back(static_cast<std::uint8_t>(index & 0xFF));
  }

  for (std::size_t length = 0; length <= image.size(); ++length) {
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    INFO("cut length " << length);
    if (length == 0) {
      CHECK_THROWS_AS(read_rk_cas(cut, RkFormat::Rk20), TapeFormatError);
    } else {
      const auto blocks = read_rk_cas(cut, RkFormat::Rk20);
      REQUIRE(blocks.size() == 1);
      CHECK(blocks[0].data == cut);
      CHECK(blocks[0].periods.size() <= (257 + cut.size()) * 16);
    }
  }
}

TEST_CASE("RK tape: uniform and empty images are handled safely", "[rk_cas][damage]") {
  const std::vector<std::uint8_t> ff(4096, 0xFF);
  const auto ff_blocks = read_rk_cas(ff, RkFormat::Gam);
  REQUIRE(ff_blocks.size() == 1);
  CHECK(ff_blocks[0].data.size() == 4096);

  const std::vector<std::uint8_t> zero(4096, 0);
  const auto zero_blocks = read_rk_cas(zero, RkFormat::Rk20);
  REQUIRE(zero_blocks.size() == 1);
  CHECK(zero_blocks[0].data.size() == 4096);

  CHECK_THROWS_AS(read_rk_cas({}, RkFormat::Gam), TapeFormatError);
}

TEST_CASE("RK tape: all declared formats accept an empty data block only when data exists", "[rk_cas][damage]") {
  const std::vector<std::uint8_t> image = {0, 0xFF};
  for (const RkFormat format :
       {RkFormat::Rk20, RkFormat::Rk22, RkFormat::Rk60, RkFormat::Gam, RkFormat::Rk14, RkFormat::Rk10}) {
    const auto blocks = read_rk_cas(image, format);
    REQUIRE(blocks.size() == 1);
    CHECK(blocks[0].data == image);
    CHECK_FALSE(blocks[0].periods.empty());
  }
}

TEST_CASE("RK tape: a 4096-byte image does not ask for gigabytes", "[rk_cas][damage]") {
  std::vector<std::uint8_t> image(4096);
  for (std::size_t index = 0; index < image.size(); ++index) {
    image[index] = static_cast<std::uint8_t>((index & 1) == 0 ? 0 : 0xFF);
  }
  const auto blocks = read_rk_cas(image, RkFormat::Rk60);
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].data.size() == 4096);
  CHECK(blocks[0].periods.size() <= (257 + image.size()) * 16);
}

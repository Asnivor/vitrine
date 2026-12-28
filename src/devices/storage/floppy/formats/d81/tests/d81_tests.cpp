// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/d81/d81.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::size_t kD81Size = 80 * 40 * 256;

std::vector<std::uint8_t> d81_sample() {
  std::vector<std::uint8_t> image(kD81Size, 0);
  for (std::size_t sector = 0; sector < 80 * 40; ++sector) {
    const std::size_t at = sector * 256;
    image[at] = static_cast<std::uint8_t>(sector / 40);
    image[at + 1] = static_cast<std::uint8_t>(sector % 40);
  }
  return image;
}

} // namespace

TEST_CASE("D81 maps logical sectors to 80 two-sided physical tracks", "[d81]") {
  const auto image = d81_sample();
  REQUIRE(is_d81(image));
  const auto disk = load_d81(image);
  CHECK(disk.cylinders() == 80);
  CHECK(disk.sides() == 2);

  const auto side0 = disk.track(79, 0);
  const auto side1 = disk.track(79, 1);
  REQUIRE(side0 != nullptr);
  REQUIRE(side1 != nullptr);
  CHECK(side0->cell_count() > 0);
  CHECK(side1->cell_count() > 0);
  CHECK(to_d81(disk) == image);
}

TEST_CASE("D81 error bytes are accepted and ignored", "[d81]") {
  auto image = d81_sample();
  image.resize(kD81Size + 80 * 40, 0);
  REQUIRE(is_d81(image));
  const auto disk = load_d81(image);
  CHECK(disk.cylinders() == 80);
  CHECK(disk.sides() == 2);
  CHECK(to_d81(disk) == d81_sample());
}

TEST_CASE("D81 rejects empty and wrong sizes", "[d81]") {
  CHECK_FALSE(is_d81({}));
  CHECK_FALSE(is_d81(std::vector<std::uint8_t>(kD81Size - 1)));
  CHECK_FALSE(is_d81(std::vector<std::uint8_t>(kD81Size + 1)));
  CHECK_FALSE(is_d81(std::vector<std::uint8_t>(kD81Size + 80 * 40 + 1)));

  CHECK_THROWS_AS(load_1581_disk({}, "empty.d81"), DiskFormatError);
  CHECK_THROWS_AS(load_1581_disk(std::vector<std::uint8_t>(kD81Size - 1), "short.d81"), DiskFormatError);
}

TEST_CASE("D81 physical side mapping is read back exactly", "[d81]") {
  auto image = d81_sample();
  const auto disk = load_d81(image);

  const auto first = disk.track(0, 0);
  const auto second = disk.track(0, 1);
  REQUIRE(first != nullptr);
  REQUIRE(second != nullptr);
  WeakBitRng rng;
  CHECK(mfm_format::decode_sectors(*first, rng).size() == 10);
  CHECK(mfm_format::decode_sectors(*second, rng).size() == 10);
}

} // namespace vitrine::devices

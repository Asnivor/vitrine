// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/luxor/abc_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> patterned(std::size_t bytes) {
  std::vector<std::uint8_t> image(bytes);
  for (std::size_t i = 0; i < bytes; ++i) {
    image[i] = static_cast<std::uint8_t>((i * 7) ^ (i >> 8) ^ (i >> 15));
  }
  return image;
}

std::uint8_t first_byte(const FluxDisk& disk, int cylinder, int side, int sector) {
  WeakBitRng rng{0};
  const auto track = disk.track(cylinder, side);
  REQUIRE(track != nullptr);
  for (const auto& entry : mfm_format::decode_sectors(*track, rng)) {
    if (entry.r == sector) {
      REQUIRE(entry.data_crc_ok);
      return entry.data[0];
    }
  }
  FAIL("the sector isn't there");
  return 0;
}

} // namespace

TEST_CASE("Luxor ABC: every sector image comes back as it went in", "[abc80][abc800][disk]") {
  for (const std::size_t bytes : {std::size_t{81920}, std::size_t{163840}, std::size_t{655360}, std::size_t{1025024}}) {
    CAPTURE(bytes);
    auto image = patterned(bytes);
    if (bytes == 163840) {
      image[0x810] = 0;
    }
    REQUIRE(is_abc_disk_size(image.size()));
    const auto disk = load_abc_disk(image);
    const auto written = write_abc_disk(disk, "work.img", false);
    REQUIRE(written.has_value());
    CHECK(written->extension == "img");
    CHECK(written->image == image);
  }
}

TEST_CASE("Luxor ABC: an ABC 830 image in DOS's order is put in the disk's", "[abc80][abc800][disk]") {
  auto image = patterned(163840);
  image[0x810] = 0x03;
  REQUIRE(is_interleaved_abc_disk(image));
  const auto disk = load_abc_disk(image);
  CHECK(first_byte(disk, 0, 0, 1) == image[0]);
  CHECK(first_byte(disk, 0, 0, 2) == image[7 * 256]);
  CHECK(first_byte(disk, 0, 0, 16) == image[9 * 256]);
  const auto written = write_abc_disk(disk, "work.dsk", true);
  REQUIRE(written.has_value());
  CHECK(written->extension == "dsk");
  CHECK(written->image == image);
}

TEST_CASE("Luxor ABC: a two-sided image holds one side after the other", "[abc800][disk]") {
  const auto image = patterned(655360);
  const auto disk = load_abc_disk(image);
  CHECK(first_byte(disk, 3, 1, 5) == image[(80 + 3) * 4096 + 4 * 256]);
}

TEST_CASE("Luxor ABC: other sizes are refused", "[abc80][abc800][disk]") {
  CHECK_THROWS_AS(load_abc_disk(std::vector<std::uint8_t>(1000)), DiskFormatError);
}

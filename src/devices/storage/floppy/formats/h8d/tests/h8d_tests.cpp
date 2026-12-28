// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/h8d/h8d.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::size_t kOneSide = 102'400;

// An HDOS 2 disk by its first bytes, with volume 7, and every sector different.
std::vector<std::uint8_t> image(std::size_t size) {
  std::vector<std::uint8_t> bytes(size);
  for (std::size_t index = 0; index < size; ++index) {
    bytes[index] = static_cast<std::uint8_t>(index * 7 + index / 256);
  }
  bytes[0] = 0xC3;
  bytes[1] = 0xA0;
  bytes[2] = 0x22;
  bytes[0x900] = 7;
  bytes[0x910] = 0;
  return bytes;
}

} // namespace

TEST_CASE("H8D: a disk's size gives its sides and tracks", "[h8d][disk]") {
  const auto one = read_h8d(image(kOneSide));
  CHECK(one.layout().cylinders == 40);
  CHECK(one.layout().sides == 1);
  const auto two = read_h8d(std::vector<std::uint8_t>(2 * kOneSide));
  CHECK(two.layout().cylinders == 40);
  CHECK(two.layout().sides == 2);
  auto labelled = image(2 * kOneSide);
  labelled[0x910] = 2;
  const auto fine = read_h8d(labelled);
  CHECK(fine.layout().cylinders == 80);
  CHECK(fine.layout().sides == 1);
  const auto both = read_h8d(image(4 * kOneSide));
  CHECK(both.layout().cylinders == 80);
  CHECK(both.layout().sides == 2);
  CHECK_THROWS_AS(read_h8d(std::vector<std::uint8_t>(kOneSide + 1)), DiskFormatError);
}

TEST_CASE("H8D: HDOS is known by its first sector, the rest by size", "[h8d][disk]") {
  CHECK(is_hdos_disk(image(kOneSide)));
  CHECK_FALSE(is_hdos_disk(std::vector<std::uint8_t>(kOneSide)));
  CHECK(is_h8d_size(kOneSide));
  CHECK_FALSE(is_h8d_size(kOneSide + 256));
}

TEST_CASE("H8D: the sectors have the headers the disk ROM looks for", "[h8d][disk]") {
  const auto disk = read_h8d(image(kOneSide));
  const auto header = [&](int cylinder, int number) {
    const auto cells = disk.sector(cylinder, 0, number);
    const auto sync = std::ranges::find(cells, std::uint8_t{0xFD});
    return std::vector<std::uint8_t>(sync + 1, sync + 5);
  };
  // the first track is volume 0 on every disk
  const std::array<std::uint8_t, 3> first{0, 0, 3};
  CHECK(header(0, 3) == std::vector<std::uint8_t>{0, 0, 3, h17_check(first)});
  const std::array<std::uint8_t, 3> later{7, 12, 9};
  CHECK(header(12, 9) == std::vector<std::uint8_t>{7, 12, 9, h17_check(later)});
}

TEST_CASE("H8D: a disk is written back as it was", "[h8d][disk]") {
  for (const std::size_t size : {kOneSide, 2 * kOneSide, 4 * kOneSide}) {
    const auto bytes = image(size);
    CHECK(write_h8d(read_h8d(bytes)) == bytes);
  }
}

namespace vitrine::devices {

TEST_CASE("H8D damage: every short prefix is rejected", "[h8d][damage]") {
  const auto bytes = image(kOneSide);
  for (std::size_t length = 0; length <= 400; ++length) {
    CHECK_FALSE(is_h8d_size(length));
    CHECK_THROWS_AS(read_h8d(std::span(bytes).first(length)), DiskFormatError);
  }
}

TEST_CASE("H8D damage: empty, FF and 00 have no accepted H8D size", "[h8d][damage]") {
  const std::vector<std::uint8_t> empty;
  const std::vector<std::uint8_t> all_ff(kOneSide, 0xFF);
  const std::vector<std::uint8_t> all_zero(kOneSide, 0);

  CHECK_FALSE(is_h8d_size(0));
  CHECK_FALSE(is_h8d_size(kOneSide - 1));
  CHECK_FALSE(is_h8d_size(kOneSide + 1));
  CHECK_FALSE(is_h8d_size(std::numeric_limits<std::size_t>::max()));
  CHECK_THROWS_AS(read_h8d(empty), DiskFormatError);
  CHECK(is_hdos_disk(all_ff) == false);
  CHECK(is_hdos_disk(all_zero) == false);
  CHECK(read_h8d(all_ff).layout().cylinders == 40);
  CHECK(read_h8d(all_zero).layout().sides == 1);
}

TEST_CASE("H8D damage: size and volume extremes stay usable", "[h8d][damage]") {
  CHECK(is_h8d_size(kOneSide));
  CHECK(is_h8d_size(2 * kOneSide));
  CHECK(is_h8d_size(4 * kOneSide));

  auto labelled = image(2 * kOneSide);
  labelled[0x900] = 0;
  labelled[0x910] = 0;
  CHECK(read_h8d(labelled).layout().cylinders == 40);

  labelled[0x900] = 0xFF;
  labelled[0x910] = 0xFF;
  const auto hostile = read_h8d(labelled);
  CHECK(hostile.layout().cylinders == 40);
  CHECK(hostile.layout().sides == 2);
  CHECK(write_h8d(hostile).size() == 2 * kOneSide);
}

} // namespace vitrine::devices

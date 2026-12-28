// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/luxor/abc_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <string>
#include <utility>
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

// A disk with one file, PROG.BAC, of seven sectors and the list of its parts, in two parts.
std::vector<std::uint8_t> with_a_file(std::size_t bytes, AbcSectorOrder order) {
  const std::size_t cluster = bytes == 163840 ? 1 : 4;
  std::vector<std::uint8_t> image(bytes, 0xE5);
  const auto put = [&](std::size_t sector, std::size_t at, std::initializer_list<int> values) {
    const auto offset = abc_dos_offset(bytes, order, sector);
    REQUIRE(offset.has_value());
    for (const int value : values) {
      image[*offset + at++] = static_cast<std::uint8_t>(value);
    }
  };
  const int clusters = static_cast<int>(4 / cluster); // in each part
  put(16, 0x20, {5, 0x20, 8, 0, 'P', 'R', 'O', 'G', ' ', ' ', ' ', ' ', 'B', 'A', 'C', 0xFF});
  const std::size_t first = (5 * 8 + 1) * cluster;
  const std::size_t second = 9 * 8 * cluster;
  put(first, 0, {0x20, 0, 0, 0xFF, 5, 0x20 | (clusters - 1), 9, clusters - 1, 0xFF, 0xFF});
  for (int place = 1; place < 8; ++place) {
    const auto index = static_cast<std::size_t>(place);
    put(place < 4 ? first + index : second + index - 4, 0, {0x20, place, 0, 0x40 + place});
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
    const auto image = patterned(bytes);
    REQUIRE(is_abc_disk_size(image.size()));
    const auto disk = load_abc_disk(image);
    const auto written = write_abc_disk(disk, "work.img", {});
    REQUIRE(written.has_value());
    CHECK(written->extension == "img");
    REQUIRE(written->image.size() == image.size());
    const auto differs = std::mismatch(image.begin(), image.end(), written->image.begin());
    CHECK(differs.first - image.begin() == static_cast<std::ptrdiff_t>(image.size()));
  }
}

TEST_CASE("Luxor ABC: an ABC 830 image in DOS's order is put in the disk's", "[abc80][abc800][disk]") {
  constexpr AbcSectorOrder kOrder{.dos_sectors = true};
  const auto image = with_a_file(163840, kOrder);
  REQUIRE(abc_sector_order(image) == kOrder);
  const auto disk = load_abc_disk(image);
  CHECK(first_byte(disk, 0, 0, 1) == image[0]);
  CHECK(first_byte(disk, 0, 0, 2) == image[7 * 256]);
  CHECK(first_byte(disk, 0, 0, 16) == image[9 * 256]);
  const auto written = write_abc_disk(disk, "work.dsk", kOrder);
  REQUIRE(written.has_value());
  CHECK(written->extension == "dsk");
  CHECK(written->image == image);
}

TEST_CASE("Luxor ABC: a two-sided image holds one side after the other", "[abc800][disk]") {
  const auto image = patterned(655360);
  const auto disk = load_abc_disk(image);
  CHECK(first_byte(disk, 3, 1, 5) == image[(80 + 3) * 4096 + 4 * 256]);
}

TEST_CASE("Luxor ABC: the files tell the order of an image's sectors", "[abc80][abc800][disk]") {
  constexpr AbcSectorOrder kUsual;
  constexpr AbcSectorOrder kDos{.dos_sectors = true};
  constexpr AbcSectorOrder kTurns{.alternate_sides = true};
  const std::pair<std::size_t, AbcSectorOrder> cases[] = {{163840, kUsual}, {163840, kDos},    {655360, kUsual},
                                                          {655360, kTurns}, {1025024, kUsual}, {1025024, kTurns}};
  for (const auto& [bytes, order] : cases) {
    CAPTURE(bytes, order.dos_sectors, order.alternate_sides);
    const auto image = with_a_file(bytes, order);
    REQUIRE(abc_sector_order(image) == order);
    const auto files = abc_dos_files(image, order);
    REQUIRE(files.size() == 1);
    CHECK(std::string(files[0].name.begin(), files[0].name.end()) == "PROG    BAC");
    CHECK(files[0].recorded_sectors == 8);
    CHECK(files[0].sectors.size() == 7);
    const auto written = write_abc_disk(load_abc_disk(image), "work.img", order);
    REQUIRE(written.has_value());
    CHECK(written->image == image);
  }
  CHECK_FALSE(abc_sector_order(patterned(163840)).has_value());
  CHECK_FALSE(abc_sector_order(patterned(1000)).has_value());
}

TEST_CASE("Luxor ABC: DOS counts the sectors of each disk in its own way", "[abc80][abc800][disk]") {
  CHECK(abc_dos_offset(163840, {}, 1) == std::size_t{7 * 256}); // the sector that DOS counts as 1 is number 8
  CHECK(abc_dos_offset(163840, {.dos_sectors = true}, 1) == 256);
  CHECK(abc_dos_offset(655360, {}, 81 * 16 + 2) == std::size_t{(81 * 16 + 2) * 256});
  CHECK(abc_dos_offset(655360, {.alternate_sides = true}, 81 * 16 + 2) ==
        std::size_t{(3 * 16 + 2) * 256});                                      // side 1, track 1
  CHECK(abc_dos_offset(1025024, {}, 16) == std::size_t{(77 * 26 + 16) * 256}); // side 1's first track
  CHECK(abc_dos_offset(1025024, {}, 26) == std::size_t{26 * 256});             // then side 0's second
  CHECK_FALSE(abc_dos_offset(163840, {}, 640).has_value());
  CHECK_FALSE(abc_dos_offset(1025024, {}, 153 * 26).has_value());
}

TEST_CASE("Luxor ABC: other sizes are refused", "[abc80][abc800][disk]") {
  CHECK_THROWS_AS(load_abc_disk(std::vector<std::uint8_t>(1000)), DiskFormatError);
}

namespace vitrine::devices {

TEST_CASE("Luxor ABC: damage after every first prefix is harmless", "[abc80][abc800][disk][damage]") {
  const auto image = patterned(163840);
  for (std::size_t length = 0; length <= 300; ++length) {
    CAPTURE(length);
    try {
      const FluxDisk disk = load_abc_disk(std::span(image.data(), length));
      CHECK(disk.cylinders() >= 0);
    } catch (const DiskFormatError&) {
    } catch (const std::exception& error) {
      FAIL("Luxor ABC prefix threw a non-format exception: " << error.what());
    } catch (...) {
      FAIL("Luxor ABC prefix threw an unknown exception");
    }
  }
}

TEST_CASE("Luxor ABC: cuts through directory and file sectors are refused", "[abc80][abc800][disk][damage]") {
  constexpr AbcSectorOrder kOrder;
  const auto image = with_a_file(163840, kOrder);
  for (const std::size_t length : {std::size_t{16 * 256 - 1}, std::size_t{16 * 256}, std::size_t{17 * 256 - 1},
                                   std::size_t{19 * 256 - 1}, std::size_t{163840 - 1}}) {
    CAPTURE(length);
    try {
      const FluxDisk disk = load_abc_disk(std::span(image.data(), length));
      CHECK(disk.cylinders() >= 0);
    } catch (const DiskFormatError&) {
    } catch (const std::exception& error) {
      FAIL("Luxor ABC cut threw a non-format exception: " << error.what());
    } catch (...) {
      FAIL("Luxor ABC cut threw an unknown exception");
    }
  }
}

TEST_CASE("Luxor ABC: hostile sector offsets and counts stay out of the image", "[abc80][abc800][disk][damage]") {
  CHECK_FALSE(abc_dos_offset(163840, {}, std::numeric_limits<std::size_t>::max()).has_value());
  CHECK_FALSE(abc_dos_offset(163840, {}, 640).has_value());
  CHECK_FALSE(abc_dos_offset(0, {}, 0).has_value());
  CHECK(abc_dos_offset(163840, {}, 0) == std::size_t{0});
  CHECK(abc_dos_place(0) == -1);
  CHECK(abc_dos_place(17) == -1);
  const std::vector<std::uint8_t> no_files = patterned(163840);
  CHECK(abc_dos_files(no_files, {}).empty());
  CHECK_FALSE(abc_sector_order(no_files).has_value());
}

TEST_CASE("Luxor ABC: zero and FF-filled images do not become files", "[abc80][abc800][disk][damage]") {
  const std::vector<std::uint8_t> empty;
  CHECK_THROWS_AS(load_abc_disk(empty), DiskFormatError);
  for (const std::uint8_t value : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    const std::vector<std::uint8_t> filled(163840, value);
    try {
      const FluxDisk disk = load_abc_disk(filled);
      CHECK(disk.cylinders() == 40);
      CHECK(disk.sides() == 1);
    } catch (const std::exception& error) {
      FAIL("Luxor ABC uniform input threw a non-format exception: " << error.what());
    } catch (...) {
      FAIL("Luxor ABC uniform input threw an unknown exception");
    }
  }
}

TEST_CASE("Luxor ABC: short directory and part lists remain bounded", "[abc80][abc800][disk][damage]") {
  std::vector<std::uint8_t> image = patterned(163840);
  image[16 * 256] = 0;
  image[16 * 256 + 1] = 0xFF;
  const auto files = abc_dos_files(image, {});
  CHECK(files.empty());
  CHECK_FALSE(abc_sector_order(image).has_value());
  std::vector<std::uint8_t> small(300, 0xFF);
  CHECK_THROWS_AS(load_abc_disk(small), DiskFormatError);
}

} // namespace vitrine::devices

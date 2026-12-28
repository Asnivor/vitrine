// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/cr560b/cr560b.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <vector>

using namespace vitrine;
using Bytes = std::vector<int>;

namespace {

constexpr int kSector = 75; // ticks of a sector at single speed

struct Bench {
  Bench() {
    std::vector<std::uint8_t> data(20 * 2048);
    for (std::size_t i = 0; i < data.size(); ++i)
      data[i] = static_cast<std::uint8_t>(i / 2048);
    disc = devices::optical::CdImage::from_iso(std::move(data));
    drive.set_clock(kSector * 75);
    drive.insert(&disc, false);
    drive.reset();
  }
  void send(std::initializer_list<int> bytes) {
    for (const int byte : bytes)
      drive.write(static_cast<std::uint8_t>(byte));
  }
  Bytes answer() {
    drive.run(2);
    Bytes bytes;
    while (drive.status_ready())
      bytes.push_back(drive.read_status());
    return bytes;
  }

  devices::optical::CdImage disc = devices::optical::CdImage::from_iso(std::vector<std::uint8_t>(2048));
  devices::Cr560b drive;
};

} // namespace

TEST_CASE("CR-560-B: a disc is reported at power-on and described when asked", "[cr560b]") {
  Bench bench;
  CHECK(bench.drive.take_media_change());
  CHECK_FALSE(bench.drive.take_media_change());

  bench.send({0x80, 0, 0, 0, 0, 0, 0});
  CHECK_FALSE(bench.drive.status_ready()); // not at once
  CHECK(bench.answer() == Bytes{0x80, 0xAA, 0x55, 0xC1});

  // One data track from 00:02:00 to 00:02:20.
  bench.send({0x8B, 0, 0, 0, 0, 0, 0});
  CHECK(bench.answer() == Bytes{0x8B, 0, 1, 1, 0, 2, 20, 0xE9});
  bench.send({0x8C, 2, 1, 0, 0, 0, 0});
  CHECK(bench.answer() == Bytes{0x8C, 0, 0x14, 1, 0, 0, 2, 0, 0, 0xE9});
  bench.send({0x8C, 2, 9, 0, 0, 0, 0});
  CHECK(bench.answer() == Bytes{0x8C, 0xF8});
}

TEST_CASE("CR-560-B: sectors come at the disc's speed, and the answer after them", "[cr560b]") {
  Bench bench;
  bench.send({0x10, 0, 2, 5, 0, 0, 2}); // two sectors from 00:02:05
  bench.drive.run(kSector - 1);
  CHECK_FALSE(bench.drive.data_ready());
  bench.drive.run(1);
  REQUIRE(bench.drive.data_ready());
  CHECK(bench.drive.read_data() == 5);
  // The second waits until the first has been taken.
  bench.drive.run(kSector);
  for (int i = 1; i < 2048; ++i)
    (void)bench.drive.read_data();
  CHECK_FALSE(bench.drive.data_ready());
  CHECK(bench.answer().empty());
  bench.drive.run(kSector);
  REQUIRE(bench.drive.data_ready());
  CHECK(bench.drive.read_data() == 6);
  for (int i = 1; i < 2048; ++i)
    (void)bench.drive.read_data();
  CHECK(bench.answer() == Bytes{0x10, 0xE9});

  // Twice as fast, by its number, whole sectors.
  bench.send({0x09, 3, 0x80, 0, 0, 0, 0});
  CHECK(bench.answer() == Bytes{0x09, 0xEB});
  bench.send({0x09, 0, 0, 2352 >> 8, 2352 & 0xFF, 0, 0});
  (void)bench.answer();
  bench.send({0x10, 0, 0, 7, 1, 0, 1});
  bench.drive.run(kSector);
  REQUIRE(bench.drive.data_ready());
  Bytes sector;
  while (bench.drive.data_ready())
    sector.push_back(bench.drive.read_data());
  REQUIRE(sector.size() == 2352);
  CHECK(sector[1] == 0xFF);
  CHECK(sector[16] == 7);
}

TEST_CASE("CR-560-B: a sector that isn't there is an error, and abort ends a read", "[cr560b]") {
  Bench bench;
  bench.send({0x10, 0, 1, 0, 1, 0, 1}); // sector 256
  bench.drive.run(kSector);
  while (bench.drive.data_ready())
    (void)bench.drive.read_data();
  CHECK(bench.answer() == Bytes{0x10, 0xF1});

  bench.send({0x10, 0, 0, 0, 1, 0, 9});
  bench.drive.run(kSector);
  CHECK(bench.drive.busy());
  bench.send({0x08});
  CHECK_FALSE(bench.drive.busy());
  bench.send({0x05, 0, 0, 0, 0, 0, 0});
  CHECK(bench.answer() == Bytes{0x05, 0xE1});
}

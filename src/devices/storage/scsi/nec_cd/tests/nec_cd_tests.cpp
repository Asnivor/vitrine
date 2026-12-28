// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/nec_cd/nec_cd.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::devices {
namespace {
using Bytes = std::vector<std::uint8_t>;

struct Bus {
  NecCd drive{750000};
  std::uint64_t time = 0;
  std::uint8_t transfer(std::uint8_t data = 0) {
    const auto value = drive.lines().data;
    drive.step({.acknowledge = true, .data = data}, ++time);
    drive.step({}, ++time);
    return value;
  }

  void select(std::array<std::uint8_t, 10> bytes) {
    drive.step({.select = true, .data = 1}, ++time);
    drive.step({}, ++time);
    for (auto byte : bytes) {
      if (drive.lines().phase() != 2) {
        break;
      }
      transfer(byte);
    }
  }

  Bytes issue(std::array<std::uint8_t, 10> bytes, int status = 0) {
    select(bytes);
    Bytes data;
    while (drive.lines().phase() == 1 && data.size() < 32) {
      data.push_back(transfer());
    }
    REQUIRE(drive.lines().phase() == 3);
    REQUIRE(transfer() == status);
    REQUIRE(drive.lines().phase() == 7);
    REQUIRE(transfer() == 0);
    REQUIRE_FALSE(drive.busy());
    return data;
  }
};

TEST_CASE("NEC CD reports the TOC, plays stereo and pauses at a sample", "[scsi][pcengine][neccd]") {
  Bus bus;
  bus.issue({0}, 2);
  REQUIRE(bus.issue({3, 0, 0, 0, 18}).at(12) == 0x3a);
  const auto disc = optical::CdImage::from_cue("FILE \"data\" BINARY\n TRACK 01 MODE1/2048\n INDEX 01 00:00:00\n"
                                               "FILE \"tone\" BINARY\n TRACK 02 AUDIO\n INDEX 01 00:00:00\n",
                                               [](std::string_view name) {
                                                 if (name == "data") {
                                                   return Bytes(75 * 2048);
                                                 }
                                                 Bytes data(2352);
                                                 data[0] = 1;
                                                 data[3] = 0xff;
                                                 data[4] = 2;
                                                 return data;
                                               });
  bus.drive.mount(&disc);
  bus.issue({0});
  REQUIRE(bus.issue({0xde}) == Bytes{1, 2, 0, 0});
  REQUIRE(bus.issue({0xde, 1}) == Bytes{0, 3, 1, 0});
  REQUIRE(bus.issue({0xde, 2, 1}) == Bytes{0, 2, 0, 4});
  REQUIRE(bus.issue({0xde, 3, 2}) == Bytes{0, 0, 75, 0});
  bus.issue({0xd8, 1, 2, 0, 0, 0, 0, 0, 0, 0x80});
  REQUIRE(bus.issue({0xdd}) == Bytes{0, 1, 2, 1, 0, 0, 0, 0, 3, 0});
  std::int16_t left, right;
  REQUIRE_FALSE(bus.drive.sample(left, right));
  REQUIRE(left == 1);
  REQUIRE(right == -256);
  bus.issue({0xda});
  REQUIRE(bus.issue({0xdd}).front() == 2);
  REQUIRE_FALSE(bus.drive.sample(left, right));
  REQUIRE(left == 0);
  bus.issue({0xd9, 2, 0, 3, 1, 0, 0, 0, 0, 0x40});
  std::vector<std::byte> state;
  auto out = emu::StateArchive::writer(state);
  bus.drive.sync_state(out);
  for (int pass = 0; pass < 2; ++pass) {
    for (int i = 1; i < 588; ++i) {
      REQUIRE(bus.drive.sample(left, right) == (i == 587));
      if (i == 1) {
        REQUIRE(left == 2);
      }
    }
    REQUIRE(bus.issue({0xdd}).front() == 3);
    auto in = emu::StateArchive::reader(state);
    bus.drive.sync_state(in);
    in.finish();
  }
  bus.issue({0xd8, 0, 0, 0, 0, 75});
  bus.issue({0xd9, 1, 0, 0, 0, 76});
  for (int i = 0; i < 589; ++i) {
    REQUIRE_FALSE(bus.drive.sample(left, right));
  }
  REQUIRE(left == 1);
}

TEST_CASE("NEC CD reads one block each 75th of a second across a state load", "[scsi][pcengine][neccd]") {
  Bytes image(4096);
  image[2047] = 12;
  image[2048] = 34;
  const auto disc = optical::CdImage::from_iso(std::move(image));
  Bus bus;
  bus.drive.mount(&disc);
  bus.issue({8, 0, 0, 0, 3}, 2);
  bus.select({8, 0, 0, 0, 2});
  REQUIRE_FALSE(bus.drive.lines().request);
  bus.time += 10000;
  bus.drive.step({}, bus.time);
  REQUIRE(bus.drive.lines().request);
  for (int i = 0; i < 2047; ++i) {
    bus.transfer();
  }
  std::vector<std::byte> state;
  auto out = emu::StateArchive::writer(state);
  bus.drive.sync_state(out);
  const auto saved = bus.time;
  for (int pass = 0; pass < 2; ++pass) {
    REQUIRE(bus.transfer() == 12);
    bus.time += 10000 - 4096 - 1;
    bus.drive.step({}, bus.time);
    REQUIRE_FALSE(bus.drive.lines().request);
    bus.drive.step({}, ++bus.time);
    REQUIRE(bus.drive.lines().request);
    REQUIRE(bus.transfer() == 34);
    auto in = emu::StateArchive::reader(state);
    bus.drive.sync_state(in);
    bus.time = saved;
  }
}
} // namespace
} // namespace vitrine::devices

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/mitsumi_cd/mitsumi_cd.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

using namespace vitrine;
using devices::MitsumiCd;

namespace {

constexpr std::size_t kSectors = 8;

devices::optical::CdImage disc() {
  std::vector<std::uint8_t> data(kSectors * 2048);
  for (std::size_t index = 0; index < data.size(); ++index) {
    data[index] = static_cast<std::uint8_t>(index / 2048 * 16 + index % 13);
  }
  return devices::optical::CdImage::from_iso(std::move(data));
}

void send(MitsumiCd& drive, std::initializer_list<int> bytes, std::int64_t time) {
  for (const int byte : bytes) {
    drive.write(0, static_cast<std::uint8_t>(byte), time);
  }
}

std::vector<int> answer(MitsumiCd& drive, std::int64_t time) {
  std::vector<int> bytes;
  while ((drive.read(1, time) & 0x04) == 0) {
    bytes.push_back(drive.read(0, time));
  }
  return bytes;
}

} // namespace

TEST_CASE("Mitsumi CD: the disc's size and its contents", "[mitsumi_cd]") {
  const auto image = disc();
  MitsumiCd drive;
  drive.reset(0);
  drive.insert(&image, false);
  send(drive, {0x40}, 0);
  CHECK(answer(drive, 0) == std::vector<int>{0x60}); // a disc, and a new one
  send(drive, {0x40}, 0);
  CHECK(answer(drive, 0) == std::vector<int>{0x40});
  send(drive, {0x10}, 0);
  CHECK(answer(drive, 0) == std::vector<int>{0x40, 1, 1, 0, 2, 8, 0, 2, 0, 0});
  send(drive, {0x50, 0x05}, 0);
  (void)answer(drive, 0);
  send(drive, {0x20}, 0);
  CHECK(answer(drive, 0) == std::vector<int>{0x40, 0x41, 0, 1, 0, 0, 8, 0, 0, 2, 0});
}

TEST_CASE("Mitsumi CD: two sectors through the port, no sooner than the disc turns", "[mitsumi_cd]") {
  const auto image = disc();
  MitsumiCd drive;
  drive.reset(0);
  drive.insert(&image, false);
  send(drive, {0x90, 0x10, 0x03}, 0);
  (void)answer(drive, 0);
  send(drive, {0xC0, 0x00, 0x02, 0x03, 0, 0, 2}, 0); // from the fourth
  (void)answer(drive, 0);
  CHECK((drive.read(1, 0) & 0x02) != 0);
  const std::int64_t first = drive.next_event();
  REQUIRE(first != MitsumiCd::kNever);
  drive.run_to(first);
  CHECK(drive.interrupt());
  CHECK((drive.read(1, first) & 0x02) == 0);
  CHECK_FALSE(drive.interrupt());
  for (int index = 0; index < 2048; ++index) {
    REQUIRE(drive.read(0, first) == ((3 * 16 + (3 * 2048 + index) % 13) & 0xFF));
  }
  CHECK(drive.interrupt()); // the sector is taken
  CHECK(drive.next_event() - first == 1'000'000 / 75);
  drive.run_to(drive.next_event());
  CHECK(drive.read(0, first + 20'000) == ((4 * 16 + (4 * 2048) % 13) & 0xFF));
}

TEST_CASE("Mitsumi CD: nothing in the drive", "[mitsumi_cd]") {
  MitsumiCd drive;
  drive.reset(0);
  send(drive, {0x10}, 0);
  CHECK(answer(drive, 0) == std::vector<int>{0x01});
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/at_fixed_disk/at_fixed_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr int kCylinders = 40;
constexpr int kHeads = 4;
constexpr int kSectors = 17;

std::shared_ptr<DiskImage> numbered_disk() {
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(kCylinders * kHeads * kSectors) * DiskImage::kSectorBytes);
  for (std::size_t sector = 0; sector < bytes.size() / DiskImage::kSectorBytes; ++sector) {
    bytes[sector * DiskImage::kSectorBytes] = static_cast<std::uint8_t>(sector);
    bytes[sector * DiskImage::kSectorBytes + 1] = static_cast<std::uint8_t>(sector >> 8);
  }
  return DiskImage::open(std::move(bytes));
}

struct Rig {
  Rig(AtFixedDisk::Kind kind) : adapter(kind), disk(numbered_disk()) {
    adapter.attach(0, disk.get());
    adapter.write(2, kSectors, time);
    adapter.write(3, 1, time);
    adapter.write(6, 0xA0 | (kHeads - 1), time);
    adapter.write(7, 0x91, time);
    wait();
  }

  void start(std::uint8_t command, int cylinder, int head, int count, int sector) {
    adapter.write(2, static_cast<std::uint8_t>(count), time);
    adapter.write(3, static_cast<std::uint8_t>(sector), time);
    adapter.write(4, static_cast<std::uint8_t>(cylinder), time);
    adapter.write(5, static_cast<std::uint8_t>(cylinder >> 8), time);
    adapter.write(6, static_cast<std::uint8_t>(0xA0 | head), time);
    adapter.write(7, command, time);
  }

  void wait() {
    while (!adapter.interrupt() && adapter.next_event() != AtFixedDisk::kNever) {
      time = adapter.next_event();
      adapter.run_to(time);
    }
  }

  AtFixedDisk adapter;
  std::shared_ptr<DiskImage> disk;
  std::int64_t time = 0;
};

} // namespace

TEST_CASE("AT fixed disk: first and last sector addresses", "[at_fixed_disk]") {
  Rig rig(AtFixedDisk::Kind::kWd1003);
  rig.start(0x20, 0, 0, 1, 1);
  rig.wait();
  CHECK(rig.adapter.read(7, rig.time) == 0x58);
  CHECK(rig.adapter.read_data(rig.time) == 0);
  for (int at = 1; at < 256; ++at) {
    (void)rig.adapter.read_data(rig.time);
  }

  rig.start(0x20, kCylinders - 1, kHeads - 1, 1, kSectors);
  rig.wait();
  CHECK(rig.adapter.read(7, rig.time) == 0x58);
  CHECK(rig.adapter.read_data(rig.time) == ((kCylinders * kHeads * kSectors - 1) & 0xFFFF));
}

TEST_CASE("AT fixed disk: missing drive and bad command", "[at_fixed_disk]") {
  AtFixedDisk adapter(AtFixedDisk::Kind::kWd1003);
  adapter.write(7, 0x20, 0);
  adapter.run_to(1'000'000);
  CHECK((adapter.read(7, 1'000'000) & 1) != 0);
  CHECK(adapter.read(1, 1'000'000) == 0x04);

  Rig rig(AtFixedDisk::Kind::kWd1003);
  rig.start(0xEC, 0, 0, 1, 1);
  rig.wait();
  CHECK(rig.adapter.read(7, rig.time) == 0x51);
  CHECK(rig.adapter.read(1, rig.time) == 0x04);
}

TEST_CASE("AT fixed disk: write protects and format leaves data alone", "[at_fixed_disk]") {
  Rig rig(AtFixedDisk::Kind::kWd1003);
  rig.start(0x30, 1, 0, 1, 1);
  CHECK_FALSE(rig.adapter.interrupt());
  CHECK((rig.adapter.alternate_status() & 0x08) != 0);
  for (int at = 0; at < 256; ++at) {
    rig.adapter.write_data(0x5A5A, rig.time);
  }
  rig.wait();
  DiskImage::Sector sector{};
  REQUIRE(rig.disk->read(17 * 4 + 0, sector));
  CHECK(std::ranges::all_of(sector, [](std::uint8_t value) { return value == 0x5A; }));

  rig.start(0x50, 1, 0, 1, 1);
  for (int at = 0; at < 256; ++at) {
    rig.adapter.write_data(0x0000, rig.time);
  }
  rig.wait();
  REQUIRE(rig.disk->read(17 * 4 + 0, sector));
  CHECK(std::ranges::all_of(sector, [](std::uint8_t value) { return value == 0x5A; }));
}

TEST_CASE("AT fixed disk: an IDE IDENTIFY block uses little-endian words", "[at_fixed_disk]") {
  Rig rig(AtFixedDisk::Kind::kIde);
  rig.start(0xEC, 0, 0, 0, 0);
  rig.wait();
  CHECK(rig.adapter.read(7, rig.time) == 0x58);
  std::uint16_t first = rig.adapter.read_data(rig.time);
  for (int at = 1; at < 256; ++at) {
    (void)rig.adapter.read_data(rig.time);
  }
  CHECK(first == 0x0040);
}

TEST_CASE("AT fixed disk: write continues after a state reload", "[at_fixed_disk]") {
  Rig rig(AtFixedDisk::Kind::kWd1003);
  rig.start(0x30, 0, 0, 1, 1);
  for (int at = 0; at < 256; ++at) {
    rig.adapter.write_data(0xA55A, rig.time);
  }

  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  rig.adapter.sync_state(writer);
  AtFixedDisk loaded(AtFixedDisk::Kind::kWd1003);
  loaded.attach(0, rig.disk.get());
  auto reader = emu::StateArchive::reader(state);
  loaded.sync_state(reader);
  loaded.run_to(1'000'000);

  DiskImage::Sector sector{};
  REQUIRE(rig.disk->read(0, sector));
  CHECK(sector[0] == 0x5A);
  CHECK(sector[1] == 0xA5);
}

} // namespace vitrine::devices

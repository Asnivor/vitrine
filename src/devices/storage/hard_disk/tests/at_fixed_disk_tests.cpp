// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/at_fixed_disk/at_fixed_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr int kCylinders = 40;
constexpr int kHeads = 4;
constexpr int kSectors = 17;

// Every sector begins with its own number.
std::shared_ptr<DiskImage> numbered_disk() {
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(kCylinders * kHeads * kSectors) * DiskImage::kSectorBytes);
  for (std::size_t sector = 0; sector < bytes.size() / DiskImage::kSectorBytes; ++sector) {
    bytes[sector * DiskImage::kSectorBytes] = static_cast<std::uint8_t>(sector);
    bytes[sector * DiskImage::kSectorBytes + 1] = static_cast<std::uint8_t>(sector >> 8);
  }
  return DiskImage::open(std::move(bytes));
}

struct Bench {
  explicit Bench(AtFixedDisk::Kind kind) : adapter(kind), disk(numbered_disk()) {
    adapter.attach(0, disk.get());
    command(0x91, 0, kHeads - 1, kSectors, 0);
  }
  // Waits for the interrupt, and takes it.
  std::uint8_t wait() {
    while (!adapter.interrupt() && adapter.next_event() != AtFixedDisk::kNever) {
      time = adapter.next_event();
      adapter.run_to(time);
    }
    CHECK(adapter.interrupt());
    return adapter.read(7, time);
  }
  void start(int value, int cylinder, int head, int count, int sector) {
    adapter.write(2, static_cast<std::uint8_t>(count), time);
    adapter.write(3, static_cast<std::uint8_t>(sector), time);
    adapter.write(4, static_cast<std::uint8_t>(cylinder), time);
    adapter.write(5, static_cast<std::uint8_t>(cylinder >> 8), time);
    adapter.write(6, static_cast<std::uint8_t>(0xA0 | head), time);
    adapter.write(7, static_cast<std::uint8_t>(value), time);
  }
  std::uint8_t command(int value, int cylinder, int head, int count, int sector) {
    start(value, cylinder, head, count, sector);
    return wait();
  }
  int take_sector() {
    const int number = adapter.read_data(time);
    for (int word = 1; word < 256; ++word) {
      (void)adapter.read_data(time);
    }
    return number;
  }

  AtFixedDisk adapter;
  std::shared_ptr<DiskImage> disk;
  std::int64_t time = 0;
};

} // namespace

TEST_CASE("AT fixed disk: sectors are read over the end of a track, an interrupt for each", "[at_fixed_disk]") {
  Bench bench(AtFixedDisk::Kind::kWd1003);
  CHECK(bench.command(0x20, 2, 3, 3, 16) == 0x58);
  const int first = (2 * kHeads + 3) * kSectors + 15;
  CHECK(bench.take_sector() == first);
  CHECK((bench.adapter.alternate_status() & 0x80) != 0);
  CHECK(bench.wait() == 0x58);
  CHECK(bench.take_sector() == first + 1);
  CHECK(bench.wait() == 0x58);
  CHECK(bench.take_sector() == first + 2);
  CHECK(bench.adapter.alternate_status() == 0x50);
  CHECK(bench.adapter.next_event() == AtFixedDisk::kNever);
  // The registers have the last sector's address.
  CHECK(bench.adapter.read(3, bench.time) == 1);
  CHECK(bench.adapter.read(4, bench.time) == 3);
  CHECK((bench.adapter.read(6, bench.time) & 15) == 0);
}

TEST_CASE("AT fixed disk: a write asks for its first sector without an interrupt", "[at_fixed_disk]") {
  Bench bench(AtFixedDisk::Kind::kWd1003);
  bench.start(0x30, 1, 0, 2, 1);
  CHECK_FALSE(bench.adapter.interrupt());
  CHECK((bench.adapter.alternate_status() & 0x08) != 0);
  for (int sector = 0; sector < 2; ++sector) {
    for (int word = 0; word < 256; ++word) {
      bench.adapter.write_data(static_cast<std::uint16_t>(0x4000 + sector), bench.time);
    }
    CHECK(bench.wait() == (sector == 0 ? 0x58 : 0x50));
  }
  CHECK(bench.command(0x20, 1, 0, 1, 2) == 0x58);
  CHECK(bench.take_sector() == 0x4001);
}

TEST_CASE("AT fixed disk: what isn't there is an error", "[at_fixed_disk]") {
  Bench bench(AtFixedDisk::Kind::kWd1003);
  CHECK(bench.command(0x20, kCylinders, 0, 1, 1) == 0x51);
  CHECK(bench.adapter.read(1, bench.time) == 0x10);
  CHECK(bench.command(0xEC, 0, 0, 1, 1) == 0x51); // IBM's adapter knows no IDENTIFY
  CHECK(bench.adapter.read(1, bench.time) == 0x04);
  bench.adapter.write(6, 0xB0, bench.time); // the second drive
  CHECK(bench.adapter.read(7, bench.time) == 0);
  // The diagnosis answers with 1, and so does a reset.
  CHECK(bench.command(0x90, 0, 0, 1, 1) == 0x50);
  CHECK(bench.adapter.read(1, bench.time) == 1);
}

TEST_CASE("AT fixed disk: an IDE drive says what it is and moves blocks", "[at_fixed_disk]") {
  Bench bench(AtFixedDisk::Kind::kIde);
  CHECK(bench.command(0xEC, 0, 0, 0, 0) == 0x58);
  std::vector<int> words;
  for (int word = 0; word < 256; ++word) {
    words.push_back(bench.adapter.read_data(bench.time));
  }
  CHECK(words[1] == kCylinders);
  CHECK(words[3] == kHeads);
  CHECK(words[6] == kSectors);
  CHECK(words[60] == kCylinders * kHeads * kSectors);
  CHECK(bench.command(0xC6, 0, 0, 4, 0) == 0x50);
  // Six sectors by their numbers, in a block of four and one of two.
  CHECK(bench.command(0xC4, 1, 0x40, 6, 44) == 0x58);
  for (int sector = 0; sector < 4; ++sector) {
    CHECK(bench.take_sector() == 0x100 + 44 + sector);
  }
  CHECK(bench.wait() == 0x58);
  CHECK(bench.take_sector() == 0x100 + 48);
  CHECK(bench.take_sector() == 0x100 + 49);
  CHECK(bench.adapter.alternate_status() == 0x50);
}

TEST_CASE("AT fixed disk: a disk's turn and seeks take time", "[at_fixed_disk]") {
  Bench bench(AtFixedDisk::Kind::kWd1003);
  const std::int64_t before = bench.time;
  (void)bench.command(0x20, 39, 0, 1, 1);
  CHECK(bench.time - before > 5'000);
  CHECK(bench.time - before < 25'000);
  CHECK(bench.adapter.steps_taken() > 0);
}

} // namespace vitrine::devices

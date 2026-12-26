// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/hard_disk/xt_fixed_disk/xt_fixed_disk.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <vector>

namespace vitrine::devices {
namespace {

// The XT's 10 MB drive: 306 cylinders, 4 heads, 17 sectors. Each sector begins with its number.
std::vector<std::uint8_t> ten_megabytes() {
  constexpr std::size_t kSectors = 306 * 4 * 17;
  std::vector<std::uint8_t> bytes(kSectors * DiskImage::kSectorBytes);
  for (std::size_t sector = 0; sector < kSectors; ++sector) {
    bytes[sector * DiskImage::kSectorBytes] = static_cast<std::uint8_t>(sector);
    bytes[sector * DiskImage::kSectorBytes + 1] = static_cast<std::uint8_t>(sector >> 8);
  }
  return bytes;
}

class Computer {
public:
  explicit Computer(std::shared_ptr<DiskImage> disk) : disk_(std::move(disk)) { adapter.attach(0, disk_.get()); }

  void command(const std::vector<int>& bytes) {
    adapter.write(2, 0, time);
    for (const int value : bytes) {
      REQUIRE((adapter.read(1, time) & 0x0D) == 0x0D); // busy, command, request
      adapter.write(0, static_cast<std::uint8_t>(value), time);
    }
  }
  bool wait_for_request() {
    for (int i = 0; i < 1000 && (adapter.read(1, time) & 1) == 0; ++i) {
      if (adapter.next_event() == XtFixedDisk::kNever) {
        return false;
      }
      time = std::max(time, adapter.next_event());
      adapter.run_to(time);
    }
    return true;
  }
  int status() {
    REQUIRE(wait_for_request());
    REQUIRE((adapter.read(1, time) & 0x0F) == 0x0F);
    return adapter.read(0, time);
  }

  XtFixedDisk adapter;
  std::int64_t time = 0;

private:
  std::shared_ptr<DiskImage> disk_;
};

} // namespace

TEST_CASE("A hard disk image has its shape from the partition table or its size", "[hard_disk]") {
  CHECK(DiskImage::open(ten_megabytes())->shape() == DiskShape{306, 4, 17});

  std::vector<std::uint8_t> partitioned(20 * 6 * 17 * DiskImage::kSectorBytes);
  partitioned[510] = 0x55;
  partitioned[511] = 0xAA;
  partitioned[0x1BE + 4] = 1;  // FAT12
  partitioned[0x1BE + 5] = 5;  // the last head
  partitioned[0x1BE + 6] = 17; // and sector
  CHECK(DiskImage::open(std::move(partitioned))->shape() == DiskShape{20, 6, 17});

  CHECK_THROWS(DiskImage::open(std::vector<std::uint8_t>(700)));
}

TEST_CASE("A hard disk image keeps what is written beside the original", "[hard_disk]") {
  const auto disk = DiskImage::open(ten_megabytes());
  DiskImage::Sector data{};
  data.fill(0x5A);
  REQUIRE(disk->write(1000, data));
  CHECK_FALSE(disk->write(disk->sectors(), data));
  DiskImage::Sector back{};
  REQUIRE(disk->read(1000, back));
  CHECK(back == data);
  REQUIRE(disk->read(1001, back));
  CHECK(back[0] == (1001 & 0xFF));
  const auto contents = disk->contents();
  CHECK(contents[1000 * 512] == 0x5A);
  CHECK(contents.size() == disk->sectors() * 512);
}

TEST_CASE("The XT's fixed disk adapter reads, writes and reports errors", "[hard_disk]") {
  const auto disk = DiskImage::open(ten_megabytes());
  Computer computer(disk);

  computer.command({0x00, 0, 0, 0, 0, 0});
  CHECK(computer.status() == 0);

  // A drive's shape goes over as data, after the command: 306 cylinders, 4 heads, write current from 306,
  // precompensation from 0, bursts of 11 bits.
  computer.command({0x0C, 0, 0, 0, 0, 0});
  for (const int value : {1, 0x32, 4, 1, 0x32, 0, 0, 11}) {
    REQUIRE(computer.wait_for_request());
    CHECK((computer.adapter.read(1, computer.time) & 0x0F) == 0x09); // busy, data, from the computer, request
    computer.adapter.write(0, static_cast<std::uint8_t>(value), computer.time);
  }
  CHECK(computer.status() == 0);

  // Two sectors over the end of a track: cylinder 260, head 1, sector 16.
  computer.command({0x08, 1, 0x40 | 16, 4, 2, 5});
  for (int sector = 0; sector < 2; ++sector) {
    REQUIRE(computer.wait_for_request());
    CHECK((computer.adapter.read(1, computer.time) & 0x0F) == 0x0B); // busy, to the computer, request
    const int number = (260 * 4 + 1) * 17 + 16 + sector;
    CHECK(computer.adapter.read(0, computer.time) == (number & 0xFF));
    CHECK(computer.adapter.read(0, computer.time) == number >> 8);
    for (int i = 2; i < 512; ++i) {
      (void)computer.adapter.read(0, computer.time);
    }
  }
  CHECK(computer.status() == 0);

  // By DMA, with the interrupt.
  computer.adapter.write(3, 3, computer.time);
  computer.command({0x0A, 2, 3, 7, 1, 5});
  REQUIRE(computer.wait_for_request());
  REQUIRE(computer.adapter.data_request());
  for (int i = 0; i < 512; ++i) {
    computer.adapter.dma_write(0xC3, computer.time);
  }
  CHECK_FALSE(computer.adapter.data_request());
  CHECK_FALSE(computer.adapter.interrupt());
  CHECK(computer.status() == 0);
  DiskImage::Sector back{};
  REQUIRE(disk->read((7 * 4 + 2) * 17 + 3, back));
  CHECK(std::ranges::all_of(back, [](std::uint8_t value) { return value == 0xC3; }));
  CHECK_FALSE(computer.adapter.interrupt()); // taking the status ends it

  // There is no second drive, no cylinder 400, and no command FFh.
  computer.adapter.write(3, 0, computer.time);
  struct Refusal {
    std::vector<int> command;
    int error;
  };
  const std::vector<Refusal> refusals{
      {{0x00, 0x20, 0, 0, 0, 0}, 0x04}, {{0x08, 0, 0x40, 0x90, 1, 5}, 0x94}, {{0xFF, 0, 0, 0, 0, 0}, 0x20}};
  for (const auto& [command, error] : refusals) {
    computer.command(command);
    CHECK((computer.status() & 2) != 0);
    computer.command({0x03, 0, 0, 0, 0, 0});
    REQUIRE(computer.wait_for_request());
    CHECK(computer.adapter.read(0, computer.time) == error);
    for (int i = 1; i < 4; ++i) {
      (void)computer.adapter.read(0, computer.time);
    }
    CHECK(computer.status() == 0);
  }
}

TEST_CASE("The XT's adapter asks for a command's data only after a moment", "[hard_disk]") {
  Computer computer(DiskImage::open(ten_megabytes()));
  constexpr int kInitialize = 0x0C;
  constexpr int kWriteBuffer = 0x0F;
  for (const int command : {kInitialize, kWriteBuffer}) {
    computer.command({command, 0, 0, 0, 0, 0});
    CHECK((computer.adapter.read(1, computer.time) & 0x09) == 0x08); // busy, no request
    REQUIRE(computer.wait_for_request());
    CHECK((computer.adapter.read(1, computer.time) & 0x0F) == 0x09); // a request for data
    computer.adapter.write(1, 0, computer.time);
  }
}

} // namespace vitrine::devices

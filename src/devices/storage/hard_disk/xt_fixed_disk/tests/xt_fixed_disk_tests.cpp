// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/hard_disk/xt_fixed_disk/xt_fixed_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::size_t kSectors = 306 * 4 * 17;

std::shared_ptr<DiskImage> numbered_disk() {
  std::vector<std::uint8_t> bytes(kSectors * DiskImage::kSectorBytes);
  for (std::size_t sector = 0; sector < kSectors; ++sector) {
    bytes[sector * DiskImage::kSectorBytes] = static_cast<std::uint8_t>(sector);
    bytes[sector * DiskImage::kSectorBytes + 1] = static_cast<std::uint8_t>(sector >> 8);
  }
  return DiskImage::open(std::move(bytes));
}

struct Rig {
  Rig() { adapter.attach(0, disk.get()); }

  void command(std::initializer_list<std::uint8_t> values) {
    adapter.write(2, 0, time);
    for (const std::uint8_t value : values) {
      adapter.write(0, value, time);
    }
  }

  void wait() {
    for (int i = 0; i < 1000 && adapter.next_event() != XtFixedDisk::kNever; ++i) {
      time = std::max(time, adapter.next_event());
      adapter.run_to(time);
    }
  }

  std::shared_ptr<DiskImage> disk = numbered_disk();
  XtFixedDisk adapter;
  std::int64_t time = 0;
};

} // namespace

TEST_CASE("XT fixed disk: read first and last sectors", "[xt_fixed_disk]") {
  Rig rig;
  rig.command({0x08, 0, 0, 0, 1, 0});
  rig.wait();
  CHECK((rig.adapter.read(1, rig.time) & 0x0B) == 0x0B);
  CHECK(rig.adapter.read(0, rig.time) == 0);
  for (int at = 1; at < 512; ++at) {
    (void)rig.adapter.read(0, rig.time);
  }
  rig.wait();
  CHECK(rig.adapter.read(0, rig.time) == 0); // its status

  // Cylinder 305 is 256 plus 49, head 3 and the last sector is 16: 305 * 4 * 17 + 3 * 17 + 16.
  rig.command({0x08, 0x40 | 3, 0x40 | 16, 49, 1, 0});
  rig.wait();
  CHECK((rig.adapter.read(1, rig.time) & 0x0B) == 0x0B);
  CHECK(rig.adapter.read(0, rig.time) == (20807 & 0xFF));
  CHECK(rig.adapter.read(0, rig.time) == (20807 >> 8));
}

TEST_CASE("XT fixed disk: missing drive, bad address and bad command", "[xt_fixed_disk]") {
  Rig rig;
  rig.command({0x00, 0x20, 0, 0, 0, 0});
  rig.wait();
  CHECK((rig.adapter.read(1, rig.time) & 2) == 2);
  rig.command({0x03, 0, 0, 0, 0, 0});
  rig.wait();
  CHECK(rig.adapter.read(0, rig.time) == 0x04);

  rig.command({0x08, 0, 0x40, 0x90, 1, 0});
  rig.wait();
  CHECK((rig.adapter.read(1, rig.time) & 2) != 0);
  rig.command({0xFF, 0, 0, 0, 0, 0});
  rig.wait();
  rig.command({0x03, 0, 0, 0, 0, 0});
  rig.wait();
  CHECK(rig.adapter.read(0, rig.time) == 0x20);

  XtFixedDisk empty;
  empty.attach(0, nullptr);
  empty.write(2, 0, 0);
  empty.write(0, 0, 0);
  empty.write(0, 0, 0);
  empty.write(0, 0, 0);
  empty.write(0, 0, 0);
  empty.write(0, 0, 0);
  empty.write(0, 0, 0);
  empty.run_to(10'000);
  CHECK((empty.read(1, 10'000) & 2) != 0);
}

TEST_CASE("XT fixed disk: writes continue after a state reload", "[xt_fixed_disk]") {
  Rig rig;
  rig.command({0x0A, 0, 0, 0, 1, 0});
  rig.adapter.write(3, 1, rig.time); // by DMA
  rig.wait();
  REQUIRE(rig.adapter.data_request());
  for (int at = 0; at < 256; ++at) {
    rig.adapter.dma_write(0x5A, rig.time);
  }

  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  rig.adapter.sync_state(writer);
  XtFixedDisk loaded;
  loaded.attach(0, rig.disk.get());
  auto reader = emu::StateArchive::reader(state);
  loaded.sync_state(reader);

  for (int at = 0; at < 256; ++at) {
    loaded.dma_write(0xA5, rig.time);
  }
  loaded.run_to(1'000'000);
  DiskImage::Sector sector{};
  REQUIRE(rig.disk->read(0, sector));
  CHECK(sector[0] == 0x5A);
  CHECK(sector[511] == 0xA5);
}

TEST_CASE("XT fixed disk: reset clears the control and interrupt state", "[xt_fixed_disk]") {
  Rig rig;
  rig.adapter.write(3, 3, rig.time); // enable DMA and interrupts
  rig.command({0x00, 0, 0, 0, 0, 0});
  rig.wait();

  CHECK(rig.adapter.peek(1) == 0x2F);
  CHECK(rig.adapter.interrupt());
  rig.adapter.write(1, 0, rig.time);

  CHECK(rig.adapter.peek(1) == 0);
  CHECK_FALSE(rig.adapter.interrupt());
  CHECK_FALSE(rig.adapter.data_request());
  CHECK(rig.adapter.peek(2) == 0);
}

TEST_CASE("XT fixed disk: status read acknowledges the interrupt", "[xt_fixed_disk]") {
  Rig rig;
  rig.adapter.write(3, 2, rig.time); // interrupt enable only
  rig.command({0x00, 0, 0, 0, 0, 0});
  rig.wait();

  REQUIRE(rig.adapter.interrupt());
  CHECK(rig.adapter.peek(1) == 0x2F); // interrupt, busy, request, direction and command/status
  CHECK(rig.adapter.read(0, rig.time) == 0);
  CHECK_FALSE(rig.adapter.interrupt());
  CHECK(rig.adapter.peek(1) == 0);
}

TEST_CASE("XT fixed disk: DMA enable controls a write's data request", "[xt_fixed_disk]") {
  Rig rig;
  rig.command({0x0A, 0, 0, 0, 1, 0});
  rig.adapter.write(3, 0, rig.time);
  rig.wait();
  CHECK_FALSE(rig.adapter.data_request());

  rig.adapter.write(3, 1, rig.time); // enable DMA
  CHECK(rig.adapter.data_request());
  CHECK((rig.adapter.peek(1) & 0x19) == 0x19); // busy, request and DMA request
}

TEST_CASE("XT fixed disk: read count wraps from sector 16 to the next head", "[xt_fixed_disk]") {
  Rig rig;
  rig.command({0x08, 3, 0x40 | 16, 0, 4, 0});
  for (int sector = 0; sector < 4; ++sector) {
    rig.wait();
    CHECK((rig.adapter.read(1, rig.time) & 0x0B) == 0x0B);
    for (int at = 0; at < 512; ++at) {
      (void)rig.adapter.read(0, rig.time);
    }
  }

  DiskImage::Sector first{};
  const std::uint64_t sector_16 = 3 * 17 + 16;
  REQUIRE(rig.disk->read(sector_16, first));
  CHECK(first[0] == static_cast<std::uint8_t>(sector_16));
  // Sector 16 is at the end of head 3. The next sector is 0 on cylinder 1, head 0.
  DiskImage::Sector next{};
  REQUIRE(rig.disk->read(17 * 4, next));
  CHECK(next[0] == static_cast<std::uint8_t>(17 * 4));
}

TEST_CASE("XT fixed disk: out-of-range address gives valid sense bytes", "[xt_fixed_disk]") {
  Rig rig;
  rig.command({0x08, 0x03, 0xC0, 0x30, 1, 0});
  rig.wait();

  CHECK(rig.adapter.peek(1) == 0x2F); // interrupt, busy, request, direction and command/status
  rig.command({0x03, 0, 0, 0, 0, 0});
  rig.wait();

  CHECK(rig.adapter.read(0, rig.time) == 0x94); // no sector (14h) plus address-valid (80h)
  CHECK(rig.adapter.read(0, rig.time) == 0x03); // drive 0, head 3
  CHECK(rig.adapter.read(0, rig.time) == 0xC0); // cylinder high and sector low
  CHECK(rig.adapter.read(0, rig.time) == 0x30); // cylinder low
}

TEST_CASE("XT fixed disk: read burst length is eleven bytes", "[xt_fixed_disk]") {
  Rig rig;
  rig.command({0x0D, 0, 0, 0, 0, 0});
  rig.wait();

  CHECK((rig.adapter.peek(1) & 0x0B) == 0x0B);
  CHECK(rig.adapter.read(0, rig.time) == 11);
  rig.wait();
  CHECK(rig.adapter.peek(1) == 0x2F);
}

TEST_CASE("XT fixed disk: initialize accepts parameters and completes", "[xt_fixed_disk]") {
  Rig rig;
  rig.adapter.write(2, 0, rig.time);
  for (const std::uint8_t value :
       std::initializer_list<std::uint8_t>{0x0C, 0, 7, 3, 306 & 0xFF, 17, 0, 0, 0, 0, 0, 0, 0, 0}) {
    rig.adapter.write(0, value, rig.time);
  }
  rig.wait();

  CHECK(rig.adapter.peek(1) == 0x2F); // interrupt and the status-stage bits
  CHECK(rig.adapter.read(0, rig.time) == 0);
  CHECK(rig.adapter.peek(1) == 0);
}

TEST_CASE("XT fixed disk: a read continues alike after a state reload", "[xt_fixed_disk]") {
  Rig rig;
  rig.command({0x08, 0, 0, 0, 1, 0});
  rig.wait();
  (void)rig.adapter.read(0, rig.time);
  for (int at = 1; at < 256; ++at) {
    (void)rig.adapter.read(0, rig.time);
  }

  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  rig.adapter.sync_state(writer);
  XtFixedDisk loaded;
  loaded.attach(0, rig.disk.get());
  auto reader = emu::StateArchive::reader(state);
  loaded.sync_state(reader);

  std::array<std::uint8_t, 256> original{};
  std::array<std::uint8_t, 256> restored{};
  for (std::size_t at = 0; at < original.size(); ++at) {
    original.at(at) = rig.adapter.read(0, rig.time);
    restored.at(at) = loaded.read(0, rig.time);
  }
  CHECK(original == restored);
  rig.wait();
  loaded.run_to(rig.time);
  CHECK((rig.adapter.read(1, rig.time) & 0x20) != 0);
  CHECK((loaded.read(1, rig.time) & 0x20) != 0);
}

TEST_CASE("XT fixed disk: a plain image cut at every leading byte is rejected", "[xt_fixed_disk][damage]") {
  for (std::size_t length = 0; length <= 511; ++length) {
    INFO("cut length " << length);
    CHECK_THROWS_AS(DiskImage::open(std::vector<std::uint8_t>(length)), std::runtime_error);
  }
}

TEST_CASE("XT fixed disk: empty, zero-filled and FF-filled sectors stay usable", "[xt_fixed_disk][damage]") {
  CHECK_THROWS_AS(DiskImage::open(std::vector<std::uint8_t>{}), std::runtime_error);

  for (const std::uint8_t fill : {0x00, 0xFF}) {
    INFO("sector fill " << static_cast<unsigned>(fill));
    const auto disk = DiskImage::open(std::vector<std::uint8_t>(DiskImage::kSectorBytes, fill));
    REQUIRE(disk->sectors() == 1);
    DiskImage::Sector sector{};
    CHECK(disk->read(0, sector));
    CHECK(disk->read(1, sector) == false);
  }
}

TEST_CASE("XT fixed disk: command blocks cut in the middle are never executed", "[xt_fixed_disk][damage]") {
  for (int length = 0; length < 6; ++length) {
    XtFixedDisk adapter;
    adapter.write(2, 0, 0);
    for (int at = 0; at < length; ++at) {
      adapter.write(0, 0, 0);
    }
    adapter.run_to(1'000'000);
    INFO("command bytes " << length);
    CHECK_FALSE(adapter.interrupt());
    CHECK(adapter.next_event() == XtFixedDisk::kNever);
  }
}

TEST_CASE("XT fixed disk: a malformed 512-byte image does not grow or leak sectors", "[xt_fixed_disk][damage]") {
  std::vector<std::uint8_t> bytes(DiskImage::kSectorBytes, 0);
  bytes[510] = 0x55;
  bytes[511] = 0xAA;
  const auto disk = DiskImage::open(std::move(bytes));
  REQUIRE(disk->sectors() == 1);
  DiskImage::Sector sector{};
  CHECK(disk->read(UINT64_MAX, sector) == false);
  CHECK(disk->write(UINT64_MAX, sector) == false);
  CHECK(disk->changes() == 0);
}

} // namespace vitrine::devices

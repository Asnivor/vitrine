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

} // namespace vitrine::devices

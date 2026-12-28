// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/at_fixed_disk/at_fixed_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <stdexcept>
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

TEST_CASE("AT fixed disk: reset exposes ready registers and no interrupt", "[at_fixed_disk]") {
  AtFixedDisk adapter(AtFixedDisk::Kind::kIde);
  adapter.attach(0, nullptr);

  // With no drive selected the data sheet returns no ready or seek bits.
  CHECK(adapter.read(7, 0) == 0);
  CHECK(adapter.read(1, 0) == 1);
  CHECK(adapter.read(2, 0) == 1);
  CHECK(adapter.read(3, 0) == 1);
  CHECK(adapter.read(4, 0) == 0);
  CHECK(adapter.read(5, 0) == 0);
  CHECK(adapter.read(6, 0) == 0);
  CHECK_FALSE(adapter.interrupt());
}

TEST_CASE("AT fixed disk: reading status acknowledges the interrupt and control disables it", "[at_fixed_disk]") {
  Rig rig(AtFixedDisk::Kind::kIde);
  rig.start(0xEC, 0, 0, 0, 0);
  rig.wait();
  REQUIRE(rig.adapter.interrupt());

  CHECK(rig.adapter.read(7, rig.time) == 0x58);
  CHECK_FALSE(rig.adapter.interrupt());
  CHECK(rig.adapter.read(7, rig.time) == 0x58);

  rig.adapter.write_control(0x02); // nIEN in the alternate control register masks IRQ 14
  rig.start(0xEC, 0, 0, 0, 0);
  rig.wait();
  CHECK_FALSE(rig.adapter.interrupt());
}

TEST_CASE("AT fixed disk: CHS addressing wraps by sector, head and cylinder", "[at_fixed_disk]") {
  Rig rig(AtFixedDisk::Kind::kWd1003);
  rig.start(0x20, 1, kHeads - 1, 3, kSectors);
  rig.wait();
  CHECK(rig.adapter.read_data(rig.time) == ((1 * kHeads + kHeads - 1) * kSectors + kSectors - 1));
  for (int at = 1; at < 256; ++at) {
    (void)rig.adapter.read_data(rig.time);
  }
  (void)rig.adapter.read(7, rig.time); // acknowledge the first block's interrupt

  rig.wait();
  CHECK(rig.adapter.read_data(rig.time) == ((2 * kHeads) * kSectors));
  for (int at = 1; at < 256; ++at) {
    (void)rig.adapter.read_data(rig.time);
  }
  (void)rig.adapter.read(7, rig.time); // acknowledge the second block's interrupt

  rig.wait();
  CHECK(rig.adapter.read_data(rig.time) == ((2 * kHeads) * kSectors + 1));
  for (int at = 1; at < 256; ++at) {
    (void)rig.adapter.read_data(rig.time);
  }

  CHECK(rig.adapter.read(3, rig.time) == 2);
  CHECK(rig.adapter.read(4, rig.time) == 2);
  CHECK((rig.adapter.read(6, rig.time) & 15) == 0);
  CHECK(rig.adapter.read(7, rig.time) == 0x50);
}

TEST_CASE("AT fixed disk: a read resumes alike after a state reload", "[at_fixed_disk]") {
  Rig rig(AtFixedDisk::Kind::kWd1003);
  rig.start(0x20, 0, 0, 2, 1);
  rig.wait();

  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  rig.adapter.sync_state(writer);

  AtFixedDisk loaded(AtFixedDisk::Kind::kWd1003);
  loaded.attach(0, rig.disk.get());
  auto reader = emu::StateArchive::reader(state);
  loaded.sync_state(reader);

  CHECK(rig.adapter.read_data(rig.time) == 0);
  CHECK(loaded.read_data(rig.time) == 0);
  for (int at = 1; at < 256; ++at) {
    (void)rig.adapter.read_data(rig.time);
    (void)loaded.read_data(rig.time);
  }
  (void)rig.adapter.read(7, rig.time);
  (void)loaded.read(7, rig.time);

  rig.wait();
  loaded.run_to(rig.time);
  CHECK(rig.adapter.read_data(rig.time) == 1);
  CHECK(loaded.read_data(rig.time) == 1);
  for (int at = 1; at < 256; ++at) {
    (void)rig.adapter.read_data(rig.time);
    (void)loaded.read_data(rig.time);
  }

  CHECK(rig.adapter.read(7, rig.time) == 0x50);
  CHECK(loaded.read(7, rig.time) == 0x50);
  CHECK(rig.adapter.next_event() == AtFixedDisk::kNever);
  CHECK(loaded.next_event() == AtFixedDisk::kNever);
}

} // namespace vitrine::devices

namespace vitrine::devices {

TEST_CASE("AT fixed disk damage: every short plain image is refused or usable", "[at_fixed_disk][damage]") {
  for (std::size_t length = 0; length <= 300; ++length) {
    try {
      (void)DiskImage::open(std::vector<std::uint8_t>(length, 0));
    } catch (const std::runtime_error&) {
    } catch (const std::bad_alloc&) {
      FAIL("Opening a short plain image asked for unreasonable memory");
    } catch (const std::length_error&) {
      FAIL("Opening a short plain image threw length_error");
    } catch (const std::out_of_range&) {
      FAIL("Opening a short plain image threw out_of_range");
    }
  }

  auto all_zero = DiskImage::open(std::vector<std::uint8_t>(DiskImage::kSectorBytes, 0));
  auto all_ff = DiskImage::open(std::vector<std::uint8_t>(DiskImage::kSectorBytes, 0xff));
  DiskImage::Sector sector{};
  REQUIRE(all_zero->read(0, sector));
  CHECK(sector[0] == 0);
  REQUIRE(all_ff->read(0, sector));
  CHECK(sector[511] == 0xff);
  CHECK_FALSE(all_zero->read(1, sector));
}

TEST_CASE("AT fixed disk damage: an empty image and cut CHD header are safe", "[at_fixed_disk][damage]") {
  CHECK_THROWS_AS(DiskImage::open(std::vector<std::uint8_t>{}), std::runtime_error);

  std::vector<std::uint8_t> chd = {'M', 'C', 'o', 'm', 'p', 'r', 'H', 'D'};
  for (std::size_t length = 0; length <= 300; ++length) {
    try {
      std::vector<std::uint8_t> cut = chd;
      cut.resize(length);
      (void)DiskImage::open(std::move(cut));
    } catch (const std::runtime_error&) {
    } catch (const std::bad_alloc&) {
      FAIL("Opening a cut CHD asked for unreasonable memory");
    } catch (const std::length_error&) {
      FAIL("Opening a cut CHD threw length_error");
    } catch (const std::out_of_range&) {
      FAIL("Opening a cut CHD threw out_of_range");
    }
  }
}

TEST_CASE("AT fixed disk damage: CHS zero and largest addresses are checked", "[at_fixed_disk][damage]") {
  Rig rig(AtFixedDisk::Kind::kWd1003);
  rig.start(0x20, 65535, 15, 255, 255);
  rig.wait();
  CHECK(rig.adapter.read(7, rig.time) == 0x51);
  CHECK(rig.adapter.read(1, rig.time) == 0x10);

  rig.start(0x20, 0, 0, 0, 0);
  rig.wait();
  CHECK(rig.adapter.read(7, rig.time) == 0x51);
  CHECK(rig.adapter.read(1, rig.time) == 0x10);
}

} // namespace vitrine::devices

namespace vitrine::devices {

TEST_CASE("AT fixed disk: reset exposes the normal registers", "[at_fixed_disk]") {
  AtFixedDisk adapter(AtFixedDisk::Kind::kIde);
  auto disk = numbered_disk();
  adapter.attach(0, disk.get());
  adapter.write_control(0x04);
  adapter.write_control(0);

  CHECK(adapter.read(7, 0) == 0x50);
  CHECK(adapter.read(1, 0) == 1);
  CHECK(adapter.read(2, 0) == 1);
  CHECK(adapter.read(3, 0) == 1);
  CHECK(adapter.read(4, 0) == 0);
  CHECK(adapter.read(5, 0) == 0);
  CHECK(adapter.read(6, 0) == 0);
  CHECK_FALSE(adapter.busy());
  CHECK_FALSE(adapter.interrupt());
}

TEST_CASE("AT fixed disk: CHS addressing advances through the next head", "[at_fixed_disk]") {
  Rig rig(AtFixedDisk::Kind::kWd1003);
  rig.start(0x20, 0, 0, 2, kSectors);
  rig.wait();
  CHECK(rig.adapter.read(7, rig.time) == 0x58);
  // Sector 17 in CHS is the seventeenth 512-byte sector, whose linear index is 16.
  CHECK(rig.adapter.read_data(rig.time) == kSectors - 1);
  for (int at = 1; at < 256; ++at) {
    (void)rig.adapter.read_data(rig.time);
  }

  rig.wait();
  CHECK(rig.adapter.read(7, rig.time) == 0x58);
  // After the last sector of head 0, the next logical sector is cylinder 0, head 1, sector 1.
  CHECK(rig.adapter.read_data(rig.time) == kSectors);
  CHECK(rig.adapter.read(2, rig.time) == 0);
  CHECK(rig.adapter.read(3, rig.time) == 1);
  CHECK(rig.adapter.read(6, rig.time) == 0xA1);
}

TEST_CASE("AT fixed disk: sector and head outside the geometry are not found", "[at_fixed_disk]") {
  Rig rig(AtFixedDisk::Kind::kWd1003);
  rig.start(0x20, 0, kHeads, 1, 1);
  rig.wait();
  CHECK(rig.adapter.read(7, rig.time) == 0x51);
  CHECK(rig.adapter.read(1, rig.time) == 0x10);
}

TEST_CASE("AT fixed disk: Set Multiple Count accepts only powers of two through sixteen", "[at_fixed_disk]") {
  Rig rig(AtFixedDisk::Kind::kIde);
  rig.adapter.write(2, 3, rig.time);
  rig.adapter.write(7, 0xC6, rig.time);
  rig.wait();
  CHECK(rig.adapter.read(7, rig.time) == 0x51);
  CHECK(rig.adapter.read(1, rig.time) == 0x04);

  rig.adapter.write(2, 2, rig.time);
  rig.adapter.write(7, 0xC6, rig.time);
  rig.wait();
  CHECK(rig.adapter.read(7, rig.time) == 0x50);
  CHECK(rig.adapter.read(1, rig.time) == 0);
}

TEST_CASE("AT fixed disk: interrupt enable masks and status read acknowledges", "[at_fixed_disk]") {
  Rig rig(AtFixedDisk::Kind::kIde);
  rig.adapter.write_control(0x02);
  rig.start(0xEC, 0, 0, 0, 0);
  rig.wait();
  CHECK(rig.adapter.interrupt() == false);
  CHECK(rig.adapter.read(7, rig.time) == 0x58);
  CHECK(rig.adapter.interrupt() == false);

  rig.adapter.write_control(0);
  rig.start(0xEC, 0, 0, 0, 0);
  rig.wait();
  CHECK(rig.adapter.interrupt());
  CHECK(rig.adapter.read(7, rig.time) == 0x58);
  CHECK(rig.adapter.interrupt() == false);
}

TEST_CASE("AT fixed disk: a write restores mid-block and both copies finish alike", "[at_fixed_disk]") {
  Rig rig(AtFixedDisk::Kind::kWd1003);
  auto restored_disk = numbered_disk();
  rig.start(0x30, 0, 0, 1, 1);
  for (int at = 0; at < 128; ++at) {
    rig.adapter.write_data(0x1111, rig.time);
  }

  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  rig.adapter.sync_state(writer);
  AtFixedDisk restored(AtFixedDisk::Kind::kWd1003);
  restored.attach(0, restored_disk.get());
  auto reader = emu::StateArchive::reader(state);
  restored.sync_state(reader);

  for (int at = 0; at < 128; ++at) {
    rig.adapter.write_data(0x2222, rig.time);
    restored.write_data(0x2222, rig.time);
  }
  rig.wait();
  restored.run_to(1'000'000);

  DiskImage::Sector original_sector{};
  DiskImage::Sector restored_sector{};
  REQUIRE(rig.disk->read(0, original_sector));
  REQUIRE(restored_disk->read(0, restored_sector));
  CHECK(original_sector == restored_sector);
  CHECK(original_sector[0] == 0x11);
  CHECK(original_sector[255] == 0x11);
  CHECK(original_sector[256] == 0x22);
  CHECK(original_sector[511] == 0x22);
  CHECK(rig.adapter.read(7, rig.time) == 0x50);
  CHECK(restored.read(7, 1'000'000) == 0x50);
}

} // namespace vitrine::devices

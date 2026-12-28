// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/wd1002/wd1002.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <new>
#include <stdexcept>
#include <utility>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr int kSectors = 306 * 4 * 17;
constexpr std::int64_t kLong = 1'000'000; // longer than any command

struct Bench {
  Bench() : disk(DiskImage::open(std::vector<std::uint8_t>(std::size_t{kSectors} * DiskImage::kSectorBytes))) {
    board.attach(disk.get());
  }
  void address(int cylinder, int head, int sector) {
    board.write(3, static_cast<std::uint8_t>(sector), time);
    board.write(4, static_cast<std::uint8_t>(cylinder), time);
    board.write(5, static_cast<std::uint8_t>(cylinder >> 8), time);
    board.write(6, static_cast<std::uint8_t>(0xA8 | head), time); // as the Kaypro does: ECC, 512 bytes, drive 1
  }
  std::uint8_t wait() {
    time += kLong;
    return board.read(7, time);
  }
  void write_sector(std::uint8_t value) {
    board.write(7, 0x30, time);
    CHECK((board.read(7, time) & 0x08) != 0);
    for (int i = 0; i < 512; ++i) {
      board.write(0, static_cast<std::uint8_t>(value + i), time);
    }
    CHECK((board.read(7, time) & 0x80) != 0);
  }

  Wd1002 board{0};
  std::shared_ptr<DiskImage> disk;
  std::int64_t time = 0;
};

} // namespace

TEST_CASE("WD1002: a sector is written and read back", "[wd1002]") {
  Bench bench;
  bench.address(200, 3, 16);
  bench.write_sector(7);
  CHECK(bench.wait() == 0x50);
  CHECK(bench.disk->has_writes());

  bench.address(0, 0, 0);
  bench.board.write(7, 0x20, bench.time);
  CHECK(bench.wait() == 0x58);
  CHECK(bench.board.read(0, bench.time) == 0);

  bench.address(200, 3, 16);
  bench.board.write(7, 0x20, bench.time);
  CHECK((bench.board.read(7, bench.time) & 0x80) != 0);
  CHECK(bench.wait() == 0x58);
  for (int i = 0; i < 512; ++i) {
    REQUIRE(bench.board.read(0, bench.time) == static_cast<std::uint8_t>(7 + i));
  }
  CHECK(bench.board.read(7, bench.time) == 0x50);
  DiskImage::Sector last{};
  REQUIRE(bench.disk->read((200 * 4 + 3) * 17 + 16, last));
  CHECK(last[1] == 8);
}

TEST_CASE("WD1002: a sector that isn't there, and a drive that isn't", "[wd1002]") {
  Bench bench;
  bench.address(0, 0, 17);
  bench.board.write(7, 0x20, bench.time);
  CHECK((bench.wait() & 0x01) != 0);
  CHECK(bench.board.read(1, bench.time) == 0x10);

  bench.board.attach(nullptr);
  CHECK(bench.board.read(7, bench.time) == 0x01);
  bench.board.write(7, 0x10, bench.time);
  CHECK((bench.wait() & 0x41) == 0x01);
}

TEST_CASE("WD1002: formatting a track leaves the others alone", "[wd1002]") {
  Bench bench;
  bench.address(5, 1, 2);
  bench.write_sector(1);
  (void)bench.wait();
  bench.address(5, 2, 2);
  bench.write_sector(1);
  (void)bench.wait();
  bench.board.write(7, 0x50, bench.time);
  for (int i = 0; i < 512; ++i) {
    bench.board.write(0, 0, bench.time);
  }
  CHECK((bench.wait() & 0x81) == 0);
  DiskImage::Sector data{};
  REQUIRE(bench.disk->read((5 * 4 + 2) * 17 + 2, data));
  CHECK(data[0] == 0xE5);
  REQUIRE(bench.disk->read((5 * 4 + 1) * 17 + 2, data));
  CHECK(data[0] == 1);
}

TEST_CASE("WD1002: a WD1010 whose buffer the program looks after", "[wd1002]") {
  constexpr int kDataRequest = 0x08;
  constexpr int kInProgress = 0x02;
  Bench bench;
  bench.board.set_buffer_by_hand(true);
  bench.address(7, 1, 3);
  bench.board.write(7, 0x30, bench.time);
  CHECK((bench.board.read(7, bench.time) & (kDataRequest | kInProgress)) == (kDataRequest | kInProgress));
  for (int i = 0; i < 512; ++i) {
    bench.board.write(0, static_cast<std::uint8_t>(3 + i), bench.time);
  }
  bench.time += kLong;
  CHECK((bench.board.read(7, bench.time) & kDataRequest) != 0); // it waits to be told
  bench.board.buffer_ready(bench.time);
  bench.time += kLong;
  bench.board.run_to(bench.time);
  CHECK(bench.board.interrupt());
  CHECK(bench.board.read(7, bench.time) == 0x50);
  CHECK_FALSE(bench.board.interrupt()); // reading the status takes it away

  bench.board.write(7, 0x28, bench.time); // interrupts at its end
  CHECK((bench.wait() & kDataRequest) != 0);
  for (int i = 0; i < 512; ++i) {
    REQUIRE(bench.board.read(0, bench.time) == static_cast<std::uint8_t>(3 + i));
  }
  CHECK((bench.board.read(7, bench.time) & kInProgress) != 0);
  CHECK_FALSE(bench.board.interrupt());
  bench.board.buffer_ready(bench.time);
  bench.time += kLong;
  bench.board.run_to(bench.time);
  CHECK(bench.board.interrupt());
  CHECK(bench.board.read(7, bench.time) == 0x50);
}

TEST_CASE("WD1002: a command is ignored while the controller is busy", "[wd1002]") {
  Bench bench;
  bench.address(200, 3, 16);
  bench.board.write(7, 0x10, bench.time);                  // RESTORE
  CHECK((bench.board.read(7, bench.time) & 0xC0) == 0xC0); // ready and busy

  bench.board.write(7, 0x20, bench.time); // READ
  bench.wait();

  // The in-flight RESTORE still owns the controller, so it leaves the arm at cylinder zero.
  CHECK(bench.board.current_cylinder() == 0);
  CHECK(bench.board.read(1, bench.time) == 0);
  CHECK(bench.board.read(7, bench.time) == 0x50);
}

TEST_CASE("WD1002: scan ID reports the head cylinder and lowest sector", "[wd1002]") {
  Bench bench;
  bench.address(123, 2, 9);
  bench.board.write(7, 0x70, bench.time); // SEEK
  bench.wait();
  bench.board.write(7, 0x40, bench.time); // SCAN ID
  bench.wait();

  // SCAN ID replaces the task-file address with the arm's ID values.
  CHECK(bench.board.peek(3) == 0);
  CHECK(bench.board.peek(4) == 123);
  CHECK(bench.board.peek(5) == 0);
  CHECK(bench.board.peek(6) == 0xAA); // ECC, 512 bytes, drive 1, head 2
  CHECK(bench.board.read(1, bench.time) == 0);
}

TEST_CASE("WD1002: a saved write in the program-driven buffer finishes identically", "[wd1002]") {
  Bench bench;
  bench.board.set_buffer_by_hand(true);
  bench.address(9, 1, 3);
  bench.board.write(7, 0x30, bench.time); // WRITE
  for (int i = 0; i < DiskImage::kSectorBytes; ++i) {
    bench.board.write(0, static_cast<std::uint8_t>(0x40 + i), bench.time);
  }

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  bench.board.sync_state(writer);

  Bench other;
  other.board.set_buffer_by_hand(true);
  other.board.attach(bench.disk.get());
  auto reader = vitrine::emu::StateArchive::reader(state);
  other.board.sync_state(reader);

  bench.board.buffer_ready(bench.time);
  bench.time += kLong;
  bench.board.run_to(bench.time);
  other.board.buffer_ready(other.time);
  other.time += kLong;
  other.board.run_to(other.time);

  CHECK(bench.board.interrupt());
  CHECK(other.board.interrupt());
  CHECK(bench.board.read(7, bench.time) == 0x50);
  CHECK(other.board.read(7, other.time) == 0x50);
  DiskImage::Sector data{};
  const std::uint64_t sector = (9 * 4 + 1) * 17 + 3;
  REQUIRE(bench.disk->read(sector, data));
  CHECK(data[0] == 0x40);
  CHECK(data[511] == 0x3F);
}

TEST_CASE("WD1002 damage: empty, cut and filled disk images are handled", "[wd1002][damage]") {
  CHECK_THROWS_AS(DiskImage::open(std::vector<std::uint8_t>{}), std::runtime_error);

  for (std::size_t length = 0; length <= 300; ++length) {
    try {
      (void)DiskImage::open(std::vector<std::uint8_t>(length, 0));
    } catch (const std::runtime_error&) {
    } catch (const std::bad_alloc&) {
      FAIL("Opening a cut WD1002 disk asked for unreasonable memory");
    } catch (const std::length_error&) {
      FAIL("Opening a cut WD1002 disk threw length_error");
    } catch (const std::out_of_range&) {
      FAIL("Opening a cut WD1002 disk threw out_of_range");
    }
  }

  for (const std::uint8_t value : {0x00u, 0xffu}) {
    Bench bench;
    const auto filled = DiskImage::open(std::vector<std::uint8_t>(512, value));
    bench.board.attach(filled.get());
    DiskImage::Sector sector{};
    REQUIRE(filled->read(0, sector));
    CHECK(sector[0] == value);
    CHECK(sector[511] == value);
  }
}

TEST_CASE("WD1002 damage: zero and largest task-file addresses are bounded", "[wd1002][damage]") {
  Bench bench;
  bench.address(0, 0, 0);
  bench.board.write(2, 0, bench.time);
  bench.board.write(7, 0x20, bench.time);
  CHECK((bench.wait() & 0x01) == 0);

  bench.address(65535, 7, 255);
  bench.board.write(2, 255, bench.time);
  bench.board.write(7, 0x20, bench.time);
  CHECK((bench.wait() & 0x01) != 0);
  CHECK(bench.board.read(1, bench.time) == 0x10);
}

TEST_CASE("WD1002 damage: a zero-sector shape does not divide by zero", "[wd1002][damage]") {
  Bench bench;
  bench.board.set_shape(DiskShape{306, 4, 0});
  bench.address(0, 0, 0);
  bench.board.write(7, 0x20, bench.time);
  bench.wait();
  CHECK((bench.board.read(7, bench.time) & 0x01) != 0);
  CHECK(bench.board.read(1, bench.time) == 0x10);
}

TEST_CASE("WD1002 damage: zero and largest multiple counts stay bounded", "[wd1002][damage]") {
  Bench bench;
  for (const std::uint8_t count : {0u, 255u}) {
    bench.address(0, 0, 0);
    bench.board.write(2, count, bench.time);
    bench.board.write(7, 0x24, bench.time);
    bench.wait();
    CHECK(bench.board.read(7, bench.time) != 0xff);
  }
}

TEST_CASE("WD1002 damage: zero heads, one sector and largest cylinder stay usable", "[wd1002][damage]") {
  Bench bench;
  bench.board.set_shape(DiskShape{1023, 0, 1});
  bench.address(1023, 0, 0);
  bench.board.write(2, 1, bench.time);
  bench.board.write(7, 0x20, bench.time);
  bench.wait();
  CHECK(bench.board.read(7, bench.time) != 0xff);
  CHECK(bench.board.read(1, bench.time) == 0x10);
}

} // namespace vitrine::devices

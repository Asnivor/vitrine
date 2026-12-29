// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// North Star's disk controller driven as its PROM and DOS drive it, and the .nsi images' three kinds.

#include "devices/storage/floppy/controllers/northstar_mdsad/mdsad.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::int64_t kClockHz = 4'000'000;
constexpr std::int64_t kSector = kClockHz / 50;
// The controller's quarters, and what is read from the last.
constexpr int kWrite = 0x100, kOrders = 0x200, kCommand = 0x300;
constexpr int kStatusA = 0x10, kStatusB = 0x20, kStatusC = 0x30, kData = 0x40;
constexpr int kClearFlag = 1, kMotorsOn = 5, kBeginWrite = 6;

// Each byte says where it is: its track's place in the image, its sector and its offset.
std::vector<std::uint8_t> image(std::size_t sector_bytes, int sides) {
  std::vector<std::uint8_t> bytes(std::size_t{35} * 10 * sector_bytes * static_cast<std::size_t>(sides));
  for (std::size_t index = 0; index < bytes.size(); ++index) {
    bytes[index] = static_cast<std::uint8_t>(index / (10 * sector_bytes) * 16 + index / sector_bytes % 10 + index % 7);
  }
  return bytes;
}

struct Computer {
  NorthStarMdsad controller{kClockHz};
  std::int64_t clock = 0;

  explicit Computer(const std::vector<std::uint8_t>& bytes) {
    controller.drive(0).disk = std::make_shared<HardSectorDisk>(read_nsi(bytes));
    controller.reset();
    controller.read(kCommand | kStatusA | kMotorsOn, clock);
    controller.read(kOrders | 0x01, clock);
  }
  int status(int which, int command = 0) { return controller.read(kCommand | which | command, clock); }
  // Waits for the hole before `sector`, as the DOS does: the flag, then the counter.
  void find(int sector) {
    for (int tries = 0; tries < 30; ++tries) {
      status(kStatusA, kClearFlag);
      while ((status(kStatusA) & 0x80) == 0) {
        clock += 100;
      }
      if ((status(kStatusC) & 0x0F) == sector) {
        return;
      }
    }
    FAIL("the sector never came");
  }
};

} // namespace

TEST_CASE("North Star images are told apart by their size", "[northstar_mdsad]") {
  CHECK(read_nsi(image(256, 1)).layout().sector_bytes == 256);
  CHECK(read_nsi(image(512, 1)).layout().sides == 1);
  const auto two_sided = read_nsi(image(512, 2));
  CHECK(two_sided.layout().sides == 2);
  // the second side's tracks are kept from the innermost outwards
  const auto bytes = image(512, 2);
  CHECK(two_sided.sector(0, 1, 0)[0] == bytes[std::size_t{69} * 10 * 512]);
  CHECK(two_sided.sector(34, 1, 3)[5] == bytes[std::size_t{35} * 10 * 512 + 3 * 512 + 5]);
  CHECK(write_nsi(two_sided) == bytes);
  CHECK_THROWS_AS(read_nsi(std::vector<std::uint8_t>(1000)), DiskFormatError);
}

TEST_CASE("North Star controller: the flag, the window and a sector with its checksum", "[northstar_mdsad]") {
  const auto bytes = image(512, 1);
  Computer computer(bytes);
  CHECK((computer.status(kStatusB) & 0x31) == 0x31); // double density, the motors, track 0
  computer.find(4);
  CHECK((computer.status(kStatusA) & 0x08) != 0); // the window, just after the hole
  computer.clock += kSector / 10;
  CHECK((computer.status(kStatusA) & 0x0D) == 0x05); // reading, and the body found
  std::uint8_t sum = 0;
  for (std::size_t index = 0; index < 512; ++index) {
    const std::uint8_t value = static_cast<std::uint8_t>(computer.status(kData));
    REQUIRE(value == bytes[4 * 512 + index]);
    sum = static_cast<std::uint8_t>(sum ^ value);
    sum = static_cast<std::uint8_t>(sum << 1 | sum >> 7);
  }
  CHECK(computer.status(kData) == sum);
  // a step in on the line's fall, and the next track's sector
  computer.controller.read(kOrders | 0x21, computer.clock);
  computer.controller.read(kOrders | 0x31, computer.clock);
  computer.controller.read(kOrders | 0x21, computer.clock);
  CHECK((computer.status(kStatusB) & 0x01) == 0);
  computer.find(0);
  CHECK((computer.status(kStatusA) & 0x40) != 0); // the index
  CHECK(computer.status(kData) == bytes[10 * 512]);
}

TEST_CASE("North Star controller: a sector written after zeros and its sync", "[northstar_mdsad]") {
  for (const std::size_t sector_bytes : {std::size_t{256}, std::size_t{512}}) {
    Computer computer(image(sector_bytes, 1));
    const bool dense = sector_bytes == 512;
    computer.controller.read(kOrders | (dense ? 0x81 : 0x01), computer.clock);
    computer.find(7);
    computer.status(kStatusB, kBeginWrite);
    CHECK((computer.status(kStatusB) & 0x08) != 0);
    for (int zero = 0; zero < (dense ? 32 : 16); ++zero) {
      computer.controller.read(kWrite, computer.clock);
    }
    for (int sync = 0; sync < (dense ? 2 : 1); ++sync) {
      computer.controller.read(kWrite | 0xFB, computer.clock);
    }
    for (std::size_t index = 0; index < sector_bytes; ++index) {
      computer.controller.read(kWrite | static_cast<int>(index * 5 & 0xFF), computer.clock);
    }
    computer.controller.read(kWrite | 0x55, computer.clock); // the checksum, which isn't kept
    const auto written = computer.controller.drive(0).disk->sector(0, 0, 7);
    CHECK(written[0] == 0);
    CHECK(written[1] == 5);
    CHECK(written[sector_bytes - 1] == static_cast<std::uint8_t>((sector_bytes - 1) * 5));
    CHECK(computer.controller.drive(0).disk->sector(0, 0, 8)[0] == image(sector_bytes, 1)[8 * sector_bytes]);
    CHECK(computer.controller.drive(0).disk->has_writes());
  }
}

TEST_CASE("North Star single density controller: its own register, and a sector", "[northstar_mdsad]") {
  const auto bytes = image(256, 1);
  NorthStarMdsad controller(kClockHz, true);
  controller.drive(0).disk = std::make_shared<HardSectorDisk>(read_nsi(bytes));
  controller.reset();
  constexpr int kRegister = 0x300, kMotors = 0x80, kReadData = 0x40, kSecond = 0x20;
  constexpr int kNothing = 4 << 2, kClear = 5 << 2, kStepBit = 2 << 2, kInwards = 7 << 2 | 1;
  std::int64_t clock = 0;
  CHECK((controller.read(kRegister | kMotors | kNothing, clock) & 0x11) == 0x11); // the motors, track 0
  controller.read(kRegister | kMotors | kInwards, clock);
  controller.read(kRegister | kMotors | kStepBit | 1, clock);
  controller.read(kRegister | kMotors | kStepBit, clock);
  CHECK((controller.read(kRegister | kMotors | kNothing, clock) & 0x01) == 0);
  // the flag at the next hole, the sector's number, and its first bytes
  controller.read(kRegister | kMotors | kClear, clock);
  while ((controller.read(kRegister | kMotors | kNothing, clock) & 0x80) == 0) {
    clock += 100;
  }
  const int sector = controller.read(kRegister | kMotors | kSecond | kNothing, clock) & 0x0F;
  clock += kSector / 10;
  CHECK((controller.read(kRegister | kMotors | kNothing, clock) & 0x0C) == 0x0C); // it may write; the body
  for (std::size_t index = 0; index < 4; ++index) {
    CHECK(controller.read(kRegister | kMotors | kReadData, clock) ==
          bytes[10 * 256 + static_cast<std::size_t>(sector) * 256 + index]);
  }
  // a double density disk doesn't answer
  controller.drive(0).disk = std::make_shared<HardSectorDisk>(read_nsi(image(512, 1)));
  clock += 2 * kSector;
  CHECK((controller.read(kRegister | kMotors | kNothing, clock) & 0x80) == 0);
}

TEST_CASE("North Star controller: reset and the three-second motor timeout", "[northstar_mdsad]") {
  const auto bytes = image(256, 1);
  NorthStarMdsad controller(kClockHz);
  controller.drive(0).disk = std::make_shared<HardSectorDisk>(read_nsi(bytes));
  controller.reset();
  CHECK(controller.read(kCommand | kStatusA, 0) == 0x00);          // motors and sector flag are off
  CHECK((controller.read(kCommand | kStatusB, 0) & 0x09) == 0x01); // track zero, not writing

  controller.read(kCommand | kMotorsOn, 0);
  CHECK(controller.read(kCommand | kStatusA, 3 * kClockHz) == 0x00); // exactly three seconds ends the run
}

TEST_CASE("North Star controller: sector flag clear and sector counter wrap", "[northstar_mdsad]") {
  Computer computer(image(512, 1));
  computer.find(9);
  CHECK((computer.status(kStatusC) & 0x0F) == 0x09); // the ninth sector follows sectors 0 through 8

  computer.clock += kSector;
  computer.status(kStatusA, kClearFlag);
  CHECK((computer.status(kStatusC) & 0x0F) == 0x00); // ten sectors make a complete revolution
  computer.clock += kSector;
  CHECK((computer.status(kStatusA) & 0x80) != 0); // the next hole raises the flag again
}

TEST_CASE("North Star controller: write ends at the next sector hole", "[northstar_mdsad]") {
  const auto bytes = image(512, 1);
  Computer computer(bytes);
  computer.find(7);
  computer.status(kStatusB, kBeginWrite);
  CHECK((computer.status(kStatusB) & 0x08) != 0);

  computer.controller.read(kWrite | 0x00, computer.clock);
  computer.controller.read(kWrite | 0xAB, computer.clock);

  computer.clock += kSector;
  CHECK((computer.status(kStatusB) & 0x08) == 0); // the write interval lasts only until the next hole
  computer.controller.read(kWrite | 0xCD, computer.clock);
  CHECK(computer.controller.drive(0).disk->sector(0, 0, 8)[0] == bytes[8 * 512]);
}

TEST_CASE("North Star controller: read position and checksum survive a savestate", "[northstar_mdsad]") {
  const auto bytes = image(512, 1);
  Computer first(bytes);
  first.find(4);

  for (std::size_t index = 0; index < 128; ++index) {
    const std::uint8_t value = static_cast<std::uint8_t>(first.status(kData));
    CHECK(value == bytes[4 * 512 + index]);
  }

  std::vector<std::byte> state;
  {
    auto writer = vitrine::emu::StateArchive::writer(state);
    first.controller.sync_state(writer);
  }

  NorthStarMdsad second(kClockHz);
  second.drive(0).disk = std::make_shared<HardSectorDisk>(read_nsi(bytes));
  second.reset();
  {
    auto reader = vitrine::emu::StateArchive::reader(state);
    second.sync_state(reader);
    reader.finish();
  }
  std::int64_t second_clock = first.clock;

  for (std::size_t index = 128; index < 512; ++index) {
    const std::uint8_t first_value = static_cast<std::uint8_t>(first.controller.read(kCommand | kData, first.clock));
    const std::uint8_t second_value = static_cast<std::uint8_t>(second.read(kCommand | kData, second_clock));
    CHECK(first_value == bytes[4 * 512 + index]);
    CHECK(second_value == first_value);
  }
  const std::uint8_t first_checksum = static_cast<std::uint8_t>(first.controller.read(kCommand | kData, first.clock));
  const std::uint8_t second_checksum = static_cast<std::uint8_t>(second.read(kCommand | kData, second_clock));

  std::uint8_t expected_checksum = 0;
  for (std::size_t index = 0; index < 512; ++index) {
    expected_checksum = static_cast<std::uint8_t>(expected_checksum ^ bytes[4 * 512 + index]);
    expected_checksum = static_cast<std::uint8_t>(expected_checksum << 1 | expected_checksum >> 7);
  }
  CHECK(first_checksum == expected_checksum);
  CHECK(first_checksum == second_checksum);
}

TEST_CASE("A disk with a system for the Advantage is known by what that machine's PROM asks of it",
          "[northstar_mdsad]") {
  std::vector<std::uint8_t> disk(std::size_t{350} * 512);
  CHECK_FALSE(starts_advantage(disk));
  disk[0x800] = 0xF8;
  CHECK_FALSE(starts_advantage(disk));
  disk[0x80A] = 0xC3;
  CHECK(starts_advantage(disk));
  disk[0x800] = 0x20;
  CHECK_FALSE(starts_advantage(disk));
  CHECK_FALSE(starts_advantage(std::span(disk).first(100)));
}

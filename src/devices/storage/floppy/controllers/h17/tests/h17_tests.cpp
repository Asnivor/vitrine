// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The controller driven as the disk ROM drives it: count holes, ask for a sync character, take the bytes.

#include "devices/storage/floppy/controllers/h17/h17.h"
#include "devices/storage/floppy/formats/h8d/h8d.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr int kData = 0;
constexpr int kStatus = 1;
constexpr int kSync = 2;
constexpr int kLatch = 3;
constexpr int kReceived = 0x01;
constexpr int kSyncFound = 0x08;
constexpr int kEmpty = 0x80;
constexpr int kHole = 0x01;
constexpr int kTrack0 = 0x02;
constexpr int kProtected = 0x04;
constexpr int kDrive0On = 0x12;
constexpr int kStepIn = 0x60;
constexpr int kWriteGate = 0x01;
constexpr std::uint8_t kSyncCharacter = 0xFD;
constexpr std::int64_t kTurn = H17Controller::kClockHz / 5;

std::vector<std::uint8_t> image() {
  std::vector<std::uint8_t> bytes(102'400);
  for (std::size_t index = 0; index < bytes.size(); ++index) {
    bytes[index] = static_cast<std::uint8_t>(index * 5 + index / 256);
  }
  return bytes;
}

struct Computer {
  H17Controller controller;
  std::int64_t clock = 0;

  void wait(std::int64_t clocks) {
    clock += clocks;
    controller.run_to(clock);
  }
  bool wait_for(int address, int bit, bool on) {
    for (std::int64_t waited = 0; waited < 2 * kTurn; waited += 16) {
      if (((controller.read(address) & bit) != 0) == on) {
        return true;
      }
      wait(16);
    }
    return false;
  }
  // To just after a hole.
  void pass_hole() {
    REQUIRE(wait_for(kLatch, kHole, false));
    REQUIRE(wait_for(kLatch, kHole, true));
  }
  std::vector<std::uint8_t> characters(std::size_t count) {
    static_cast<void>(controller.read(kSync));
    REQUIRE(wait_for(kStatus, kSyncFound, true));
    std::vector<std::uint8_t> bytes;
    while (bytes.size() < count) {
      REQUIRE(wait_for(kStatus, kReceived, true));
      bytes.push_back(controller.read(kData));
    }
    return bytes;
  }
};

} // namespace

TEST_CASE("H-17: eleven holes pass in a turn", "[h17][disk]") {
  Computer computer;
  computer.controller.reset();
  computer.controller.drive(0).disk = std::make_shared<HardSectorDisk>(read_h8d(image()));
  computer.controller.write(kLatch, kDrive0On);
  computer.wait(100);
  int holes = 0;
  bool before = (computer.controller.read(kLatch) & kHole) != 0;
  for (std::int64_t waited = 0; waited < kTurn; waited += 16) {
    computer.wait(16);
    const bool now = (computer.controller.read(kLatch) & kHole) != 0;
    holes += now && !before ? 1 : 0;
    before = now;
  }
  CHECK(holes == 11);
}

TEST_CASE("H-17: a sector's header and data come after its sync characters", "[h17][disk]") {
  Computer computer;
  computer.controller.reset();
  computer.controller.drive(0).disk = std::make_shared<HardSectorDisk>(read_h8d(image()));
  computer.controller.write(kSync, kSyncCharacter);
  computer.controller.write(kLatch, kDrive0On);
  CHECK((computer.controller.read(kLatch) & kTrack0) != 0);
  for (int count = 0; count < 2; ++count) {
    computer.controller.write(kLatch, kDrive0On | kStepIn);
    computer.controller.write(kLatch, kDrive0On);
  }
  CHECK((computer.controller.read(kLatch) & kTrack0) == 0);
  CHECK(computer.controller.drive(0).cylinder == 2);

  computer.pass_hole();
  const auto header = computer.characters(4);
  CHECK(header[1] == 2);
  const std::size_t start = (2 * 10 + static_cast<std::size_t>(header[2])) * 256;
  const auto bytes = image();
  CHECK(computer.characters(256) ==
        std::vector<std::uint8_t>(bytes.begin() + static_cast<std::ptrdiff_t>(start),
                                  bytes.begin() + static_cast<std::ptrdiff_t>(start + 256)));
}

TEST_CASE("H-17: what is written can be read, unless the disk is protected", "[h17][disk]") {
  for (const bool is_protected : {false, true}) {
    Computer computer;
    computer.controller.reset();
    const auto disk = std::make_shared<HardSectorDisk>(read_h8d(image()));
    disk->write_protected = is_protected;
    computer.controller.drive(0).disk = disk;
    computer.controller.write(kSync, kSyncCharacter);
    computer.controller.write(kLatch, kDrive0On);
    CHECK(((computer.controller.read(kLatch) & kProtected) != 0) == is_protected);

    computer.pass_hole();
    computer.controller.write(kLatch, kDrive0On | kWriteGate);
    std::vector<std::uint8_t> sent(10, 0);
    sent.push_back(kSyncCharacter);
    for (const int value : {0x11, 0x22, 0x33}) {
      sent.push_back(static_cast<std::uint8_t>(value));
    }
    for (const std::uint8_t byte : sent) {
      REQUIRE(computer.wait_for(kStatus, kEmpty, true));
      computer.controller.write(kData, byte);
    }
    REQUIRE(computer.wait_for(kStatus, kEmpty, true));
    computer.wait(16 * 8);
    computer.controller.write(kLatch, kDrive0On);
    CHECK(disk->has_writes() == !is_protected);

    if (!is_protected) {
      computer.wait(kTurn - 200 * 16);
      CHECK(computer.characters(3) == std::vector<std::uint8_t>{0x11, 0x22, 0x33});
    }
  }
}

TEST_CASE("H-17: reset and the drive latch select, motor and step wires", "[h17][disk]") {
  H17Controller controller;
  controller.reset();

  CHECK(controller.selected() == -1);
  CHECK_FALSE(controller.motor());
  CHECK_FALSE(controller.ram_writable());
  CHECK(controller.read(kStatus) == kEmpty);

  // 08h is the third drive's select bit.
  controller.write(kLatch, 0x08);
  CHECK(controller.selected() == 2);
  CHECK_FALSE(controller.motor());
  controller.write(kLatch, kDrive0On);
  CHECK(controller.selected() == 0);
  CHECK(controller.motor());
}

TEST_CASE("H-17: stepping rises once per latch pulse and stops at track 79", "[h17][disk]") {
  H17Controller controller;
  controller.reset();

  for (int cylinder = 0; cylinder < 79; ++cylinder) {
    controller.write(kLatch, kDrive0On | kStepIn);
    controller.write(kLatch, kDrive0On);
  }
  CHECK(controller.drive(0).cylinder == 79);
  CHECK(controller.drive(0).steps == 79);

  // A further inward step is ignored at the last cylinder.
  controller.write(kLatch, kDrive0On | kStepIn);
  controller.write(kLatch, kDrive0On);
  CHECK(controller.drive(0).cylinder == 79);
  CHECK(controller.drive(0).steps == 79);
}

TEST_CASE("H-17: the data and fill registers drive the empty status", "[h17][disk]") {
  H17Controller controller;
  controller.reset();
  controller.write(kLatch, kDrive0On);

  CHECK(controller.read(kStatus) == kEmpty);
  controller.write(kStatus, 0xA5);
  CHECK(controller.read(kStatus) == kEmpty);
  controller.write(kData, 0x33);
  CHECK(controller.read(kStatus) == 0x00);

  controller.run_to(16 * 8);
  // The held byte has been loaded into the eight-bit send shift, so the holding register is empty again.
  CHECK(controller.read(kStatus) == kEmpty);
}

TEST_CASE("H-17: sync register writes and status reads follow the S2350 flags", "[h17][disk]") {
  H17Controller controller;
  controller.reset();

  controller.write(kSync, kSyncCharacter);
  CHECK(controller.read(kSync) == kSyncCharacter);
  CHECK(controller.read(kStatus) == kEmpty);

  controller.write(kSync, 0xE6);
  CHECK(controller.read(kSync) == 0xE6);
  CHECK(controller.read(kStatus) == kEmpty);
}

TEST_CASE("H-17: state saved after receive begins continues with the same bytes", "[h17][disk]") {
  Computer first;
  first.controller.reset();
  const auto disk = std::make_shared<HardSectorDisk>(read_h8d(image()));
  first.controller.drive(0).disk = disk;
  first.controller.write(kSync, kSyncCharacter);
  first.controller.write(kLatch, kDrive0On);
  first.pass_hole();

  static_cast<void>(first.controller.read(kSync));
  REQUIRE(first.wait_for(kStatus, kSyncFound, true));
  REQUIRE(first.wait_for(kStatus, kReceived, true));
  std::vector<std::uint8_t> expected{first.controller.read(kData)};

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  first.controller.sync_state(writer);

  Computer second;
  second.controller.reset();
  second.controller.drive(0).disk = disk;
  second.clock = first.clock;
  auto reader = vitrine::emu::StateArchive::reader(state);
  second.controller.sync_state(reader);
  second.controller.drive(0).disk = disk;

  for (int count = 0; count < 3; ++count) {
    REQUIRE(first.wait_for(kStatus, kReceived, true));
    REQUIRE(second.wait_for(kStatus, kReceived, true));
    expected.push_back(first.controller.read(kData));
    CHECK(second.controller.read(kData) == expected.back());
  }
  CHECK(expected.size() == 4);
}

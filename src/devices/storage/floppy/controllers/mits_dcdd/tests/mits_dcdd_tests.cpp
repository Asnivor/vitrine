// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The controller driven as the disk boot loader ROMs and MITS' software drive it.

#include "devices/storage/floppy/controllers/mits_dcdd/mits_dcdd.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/mits_dsk/mits_dsk.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::size_t kTrackSize = static_cast<std::size_t>(MitsDcdd::kSectors) * MitsDcdd::kSectorBytes;
constexpr std::int64_t kTurn = std::int64_t{MitsDcdd::kSectorClocks} * MitsDcdd::kSectors;

std::vector<std::uint8_t> image() {
  std::vector<std::uint8_t> bytes(MitsDcdd::kTracks * kTrackSize);
  for (std::size_t index = 0; index < bytes.size(); ++index) {
    const std::size_t in_sector = index % MitsDcdd::kSectorBytes;
    bytes[index] = static_cast<std::uint8_t>(in_sector == 0 ? 0x80 | index / kTrackSize : index * 3 + index / 512);
  }
  return bytes;
}

struct Computer {
  MitsDcdd controller;
  std::int64_t clock = 0;

  bool wait_for(int bit) {
    for (std::int64_t waited = 0; waited < 2 * kTurn; waited += 24) {
      if ((controller.read_status(clock) & bit) == 0) {
        return true;
      }
      clock += 24;
    }
    return false;
  }
  // Waits for a sector's hole.
  bool find(int sector) {
    for (std::int64_t waited = 0; waited < 2 * kTurn; waited += 24) {
      if (controller.read_sector(clock) == (0xC0 | sector << 1)) {
        return true;
      }
      clock += 24;
    }
    return false;
  }
  std::vector<std::uint8_t> read(int sector) {
    std::vector<std::uint8_t> bytes;
    REQUIRE(find(sector));
    for (int count = 0; count < MitsDcdd::kSectorBytes; ++count) {
      REQUIRE(wait_for(MitsDcdd::kReadDataReady));
      clock += 24;
      bytes.push_back(controller.read_data(clock));
    }
    return bytes;
  }
  void start() {
    controller.select(0);
    controller.write_control(MitsDcdd::kLoadHead, clock);
    REQUIRE(wait_for(MitsDcdd::kHeadLoaded));
  }
  void step(int control) {
    REQUIRE(wait_for(MitsDcdd::kHeadMayMove));
    controller.write_control(static_cast<std::uint8_t>(control), clock);
  }
};

} // namespace

TEST_CASE("MITS disk: a drive answers only with a disk in it", "[mits_dcdd]") {
  Computer computer;
  CHECK(computer.controller.read_status(0) == 0xFF);
  computer.controller.select(0);
  CHECK(computer.controller.read_status(0) == 0xFF);
  computer.controller.drive(0).disk = std::make_shared<HardSectorDisk>(read_mits_dsk(image()));
  // on the first track, the head up and free to move
  CHECK(computer.controller.read_status(0) == 0xA5);
  computer.controller.select(MitsDcdd::kDeselect);
  CHECK(computer.controller.read_status(0) == 0xFF);
}

TEST_CASE("MITS disk: sectors read back as in the image", "[mits_dcdd]") {
  Computer computer;
  const auto bytes = image();
  computer.controller.drive(0).disk = std::make_shared<HardSectorDisk>(read_mits_dsk(bytes));
  computer.start();
  const auto expected = [&](std::size_t track, std::size_t sector) {
    const auto from = bytes.begin() + static_cast<std::ptrdiff_t>(track * kTrackSize + sector * MitsDcdd::kSectorBytes);
    return std::vector<std::uint8_t>(from, from + MitsDcdd::kSectorBytes);
  };
  CHECK(computer.read(0) == expected(0, 0));
  CHECK(computer.read(1) == expected(0, 1)); // in the same turn
  computer.step(MitsDcdd::kStepIn);
  CHECK((computer.controller.read_status(computer.clock) & MitsDcdd::kHeadLoaded) != 0); // it settles first
  REQUIRE(computer.wait_for(MitsDcdd::kHeadLoaded));
  CHECK((computer.controller.read_status(computer.clock) & MitsDcdd::kTrackZero) != 0);
  CHECK(computer.read(31) == expected(1, 31));
  computer.step(MitsDcdd::kStepOut);
  computer.step(MitsDcdd::kStepOut); // it stops at the first
  CHECK(computer.controller.drive(0).cylinder == 0);
  CHECK(computer.controller.drive(0).steps == 2);
}

TEST_CASE("MITS disk: a sector is written and comes back", "[mits_dcdd]") {
  Computer computer;
  auto bytes = image();
  auto disk = std::make_shared<HardSectorDisk>(read_mits_dsk(bytes));
  computer.controller.drive(0).disk = disk;
  computer.start();
  const auto write = [&](int sector) {
    REQUIRE(computer.find(sector));
    computer.controller.write_control(MitsDcdd::kWriteEnable, computer.clock);
    for (int count = 0; count < MitsDcdd::kSectorBytes; ++count) {
      REQUIRE(computer.wait_for(MitsDcdd::kWriteDataWanted));
      computer.controller.write_data(static_cast<std::uint8_t>(count == 0 ? 0x80 : 200 - count), computer.clock);
    }
  };
  write(5);
  CHECK(disk->has_writes());
  const auto read = computer.read(5);
  CHECK(read[0] == 0x80);
  CHECK(read[136] == 64);
  const auto written = write_mits_dsk(*disk);
  CHECK(written.size() == bytes.size());
  CHECK(written[6 * MitsDcdd::kSectorBytes] == bytes[6 * MitsDcdd::kSectorBytes]);

  disk->write_protected = true;
  write(7);
  CHECK(write_mits_dsk(*disk) == written);
}

TEST_CASE("MITS disk images are told by their sizes and tracks", "[mits_dsk]") {
  const auto bytes = image();
  CHECK(is_mits_disk_size(bytes.size()));
  CHECK(is_mits_disk(bytes));
  CHECK_FALSE(is_mits_disk(std::vector<std::uint8_t>(bytes.size())));
  CHECK_THROWS_AS(read_mits_dsk(std::vector<std::uint8_t>(1000)), DiskFormatError);
}

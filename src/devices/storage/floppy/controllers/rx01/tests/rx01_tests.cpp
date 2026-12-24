// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/rx01/rx01.h"

#include "devices/storage/floppy/formats/disk_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using namespace vitrine;
using devices::Rx01;

constexpr std::int64_t kClockHz = 1'000'000;
constexpr devices::FloppyDriveProfile kProfile{77, 1, 360, 1, 6, 25};
constexpr int kSectorBytes = 128;
constexpr int kSectors = 26;

// The two drives, with a disk in the first whose sectors begin with their track and number.
struct Machine {
  Machine() {
    std::vector<std::uint8_t> image(77 * kSectors * kSectorBytes);
    for (std::size_t sector = 0; sector < image.size() / kSectorBytes; ++sector) {
      image[sector * kSectorBytes] = static_cast<std::uint8_t>(sector / kSectors);
      image[sector * kSectorBytes + 1] = static_cast<std::uint8_t>(sector % kSectors + 1);
    }
    const devices::DiskGeometry geometry{77, 1, kSectors, kSectorBytes, 1, 20};
    units[0].disk = std::make_shared<devices::FluxDisk>(devices::load_disk_image(image, &geometry));
    const std::array<devices::FloppyDrive*, Rx01::kDrives> list = {&units[0], &units[1]};
    controller.connect(list, kClockHz);
    controller.reset();
  }
  void wait(std::uint16_t bits) {
    constexpr int kLongest = 5 * kClockHz / 10;
    for (int step = 0; step < kLongest && (controller.read_control() & bits) == 0; ++step) {
      controller.clock(10);
    }
    REQUIRE((controller.read_control() & bits) != 0);
  }
  void command(int code, int unit = 0) {
    controller.write_control(static_cast<std::uint16_t>((code << 1) | (unit << 4) | Rx01::kGo));
    CHECK((controller.read_control() & (Rx01::kDone | Rx01::kTransfer)) == 0);
  }
  void sector(int code, int track, int number, int unit = 0) {
    command(code, unit);
    wait(Rx01::kTransfer);
    controller.write_data(static_cast<std::uint8_t>(number));
    CHECK((controller.read_control() & Rx01::kTransfer) == 0);
    wait(Rx01::kTransfer);
    controller.write_data(static_cast<std::uint8_t>(track));
    wait(Rx01::kDone);
  }
  std::vector<std::uint8_t> buffer() {
    std::vector<std::uint8_t> bytes;
    command(1);
    for (int index = 0; index < kSectorBytes; ++index) {
      wait(Rx01::kTransfer);
      bytes.push_back(controller.read_data());
    }
    wait(Rx01::kDone);
    return bytes;
  }

  std::array<devices::FloppyDrive, Rx01::kDrives> units{devices::FloppyDrive(kProfile),
                                                         devices::FloppyDrive(kProfile)};
  Rx01 controller;
};

} // namespace

TEST_CASE("The RX01 reads a sector into its buffer and empties it", "[rx01]") {
  auto machine = std::make_unique<Machine>();
  CHECK((machine->controller.read_data() & Rx01::kInitialised) != 0);
  machine->sector(3, 40, 17);
  CHECK((machine->controller.read_control() & Rx01::kError) == 0);
  const auto bytes = machine->buffer();
  CHECK(bytes[0] == 40);
  CHECK(bytes[1] == 17);
}

TEST_CASE("The RX01 writes its buffer to a sector", "[rx01]") {
  auto machine = std::make_unique<Machine>();
  machine->command(0);
  for (int index = 0; index < kSectorBytes; ++index) {
    machine->wait(Rx01::kTransfer);
    machine->controller.write_data(static_cast<std::uint8_t>(index ^ 0x5A));
  }
  machine->wait(Rx01::kDone);
  machine->sector(2, 5, 26);
  CHECK((machine->controller.read_control() & Rx01::kError) == 0);
  machine->sector(3, 5, 25);
  CHECK(machine->buffer()[1] == 25);
  machine->sector(3, 5, 26);
  const auto bytes = machine->buffer();
  CHECK(bytes[0] == 0x5A);
  CHECK(bytes[127] == (127 ^ 0x5A));
}

TEST_CASE("The RX01 says what went wrong", "[rx01]") {
  auto machine = std::make_unique<Machine>();
  const auto error = [&] {
    CHECK((machine->controller.read_control() & Rx01::kError) != 0);
    machine->command(7);
    machine->wait(Rx01::kDone);
    return machine->controller.read_data();
  };
  machine->sector(3, 77, 1);
  CHECK(error() == Rx01::kNoSuchTrack);
  machine->sector(3, 1, 27);
  CHECK(error() == Rx01::kNoSector);
  machine->sector(3, 1, 1, 1); // the drive without a disk
  CHECK(error() == Rx01::kNoSignal);
}

TEST_CASE("The RX01 interrupts when it is done", "[rx01]") {
  auto machine = std::make_unique<Machine>();
  machine->controller.write_control(Rx01::kEnable);
  CHECK(machine->controller.interrupt()); // it was done already
  machine->controller.take_interrupt();
  machine->controller.write_control(Rx01::kEnable | (5 << 1) | Rx01::kGo);
  CHECK_FALSE(machine->controller.interrupt());
  machine->wait(Rx01::kDone);
  CHECK(machine->controller.interrupt());
  CHECK((machine->controller.read_data() & Rx01::kReady) != 0);
}

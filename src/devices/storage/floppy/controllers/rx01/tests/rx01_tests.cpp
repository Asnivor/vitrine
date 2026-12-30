// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/rx01/rx01.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "emu/state_archive.h"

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

TEST_CASE("The RX01 starts reset with its initialised status", "[rx01]") {
  auto machine = std::make_unique<Machine>();
  machine->controller.write_control(Rx01::kEnable);
  CHECK(machine->controller.interrupt());
  machine->controller.write_control(Rx01::kInitialise);
  CHECK((machine->controller.read_control() & Rx01::kDone) != 0);
  CHECK((machine->controller.read_control() & Rx01::kError) == 0);
  CHECK_FALSE(machine->controller.busy());
  CHECK_FALSE(machine->controller.interrupt());
  CHECK((machine->controller.read_data() & Rx01::kInitialised) != 0);
}

TEST_CASE("The RX01 accepts exactly one full fill buffer", "[rx01]") {
  auto machine = std::make_unique<Machine>();
  machine->command(0);
  for (int index = 0; index < kSectorBytes; ++index) {
    machine->wait(Rx01::kTransfer);
    machine->controller.write_data(static_cast<std::uint8_t>(index));
  }
  machine->wait(Rx01::kDone);
  // A 128th byte (indices 0 through 127) completes the buffer. The controller is idle, so this write has no effect.
  machine->controller.write_data(0xAA);
  const auto bytes = machine->buffer();
  REQUIRE(bytes.size() == static_cast<std::size_t>(kSectorBytes));
  CHECK(bytes.front() == 0);
  CHECK(bytes.back() == 127);
}

TEST_CASE("The RX01 ignores an out of order command while filling", "[rx01]") {
  auto machine = std::make_unique<Machine>();
  machine->command(0);
  machine->wait(Rx01::kTransfer);
  machine->controller.write_data(0x12);
  // The controller is in Fill, not Idle, so a new GO cannot replace this operation.
  machine->controller.write_control((3 << 1) | Rx01::kGo);
  CHECK(machine->controller.busy());
  for (int index = 1; index < kSectorBytes; ++index) {
    machine->wait(Rx01::kTransfer);
    machine->controller.write_data(static_cast<std::uint8_t>(index));
  }
  machine->wait(Rx01::kDone);
  const auto bytes = machine->buffer();
  CHECK(bytes[0] == 0x12);
  CHECK(bytes[127] == 127);
}

TEST_CASE("The RX01 masks sector and track numbers to their register widths", "[rx01]") {
  auto machine = std::make_unique<Machine>();
  machine->sector(3, 76, 32);
  CHECK((machine->controller.read_control() & Rx01::kError) != 0);
  // Sector is five bits (0 through 31): 32 decimal is 32 - 32 = sector 0, which is not present.
  CHECK((machine->controller.read_control() & Rx01::kDone) != 0);
  machine->command(7);
  machine->wait(Rx01::kDone);
  CHECK(machine->controller.read_data() == Rx01::kNoSector);

  machine->sector(3, 128, 17);
  CHECK((machine->controller.read_control() & Rx01::kError) == 0);
  // Track is seven bits: octal 200 (128 decimal) masks to octal 0, so this addresses track 0.
  CHECK(machine->buffer()[1] == 17);
}

TEST_CASE("The RX01 marks deleted sectors on write and read", "[rx01]") {
  auto machine = std::make_unique<Machine>();
  machine->sector(6, 5, 26);
  CHECK((machine->controller.read_control() & Rx01::kError) == 0);
  CHECK((machine->controller.read_data() & Rx01::kDeleted) != 0);

  machine->sector(3, 5, 26);
  CHECK((machine->controller.read_control() & Rx01::kError) == 0);
  CHECK((machine->controller.read_data() & Rx01::kDeleted) != 0);
}

TEST_CASE("The RX01 continues a fill alike after a state restore", "[rx01]") {
  auto first = std::make_unique<Machine>();
  first->command(0);
  for (int index = 0; index < 64; ++index) {
    first->wait(Rx01::kTransfer);
    first->controller.write_data(static_cast<std::uint8_t>(index ^ 0x3C));
  }
  first->wait(Rx01::kTransfer);

  std::vector<std::byte> state;
  {
    auto writer = vitrine::emu::StateArchive::writer(state);
    first->controller.sync_state(writer);
  }
  auto second = std::make_unique<Machine>();
  {
    auto reader = vitrine::emu::StateArchive::reader(state);
    second->controller.sync_state(reader);
    reader.finish();
  }

  for (int index = 64; index < kSectorBytes; ++index) {
    first->wait(Rx01::kTransfer);
    second->wait(Rx01::kTransfer);
    const std::uint8_t value = static_cast<std::uint8_t>(index ^ 0x3C);
    first->controller.write_data(value);
    second->controller.write_data(value);
  }
  first->wait(Rx01::kDone);
  second->wait(Rx01::kDone);
  const auto first_bytes = first->buffer();
  const auto second_bytes = second->buffer();
  CHECK(first_bytes == second_bytes);
  CHECK(first_bytes.front() == 0x3C);
  CHECK(second_bytes.back() == (127 ^ 0x3C));
}

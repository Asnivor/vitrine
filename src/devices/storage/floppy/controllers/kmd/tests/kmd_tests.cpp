// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/kmd/kmd.h"

#include "devices/storage/floppy/formats/disk_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using namespace vitrine;
using devices::Kmd;

constexpr std::int64_t kClockHz = 8'000'000;
constexpr std::uint16_t kBlock = 0x0100;
constexpr std::uint16_t kData = 0x1000;

// 64K of memory, and four drives with a disk in the first whose sectors begin with their numbers.
struct Machine final : devices::KmdHost {
  Machine() : kmd(*this) {
    std::vector<std::uint8_t> image(80 * 2 * 10 * 512);
    for (std::size_t sector = 0; sector < image.size() / 512; ++sector) {
      image[sector * 512] = static_cast<std::uint8_t>(sector & 0xFF);
      image[sector * 512 + 1] = static_cast<std::uint8_t>(sector >> 8);
    }
    const devices::DiskGeometry geometry{80, 2, 10, 512, 1, 36};
    units[0].disk = std::make_shared<devices::FluxDisk>(devices::load_disk_image(image, &geometry));
    std::array<devices::FloppyDrive*, Kmd::kDrives> list{};
    for (std::size_t index = 0; index < units.size(); ++index) {
      list[index] = &units[index];
    }
    kmd.connect(list, kClockHz);
    kmd.reset();
  }
  bool kmd_read(std::uint32_t address, std::uint16_t& value) override {
    value = address / 2 < memory.size() ? memory[address / 2] : std::uint16_t{0};
    return address / 2 < memory.size();
  }
  bool kmd_write(std::uint32_t address, std::uint16_t value) override {
    if (address / 2 >= memory.size()) {
      return false;
    }
    memory[address / 2] = value;
    return true;
  }
  void command(int code, int unit, int head, int cylinder, int sector, int words) {
    memory[kBlock / 2] = static_cast<std::uint16_t>(unit | (head << 2));
    memory[kBlock / 2 + 1] = kData;
    memory[kBlock / 2 + 2] = static_cast<std::uint16_t>((cylinder << 8) | sector);
    memory[kBlock / 2 + 3] = static_cast<std::uint16_t>(words);
    kmd.write_control(static_cast<std::uint16_t>((code << 1) | Kmd::kGo | Kmd::kEnable));
    REQUIRE((kmd.read_control() & Kmd::kTransfer) != 0);
    kmd.write_data(kBlock);
    constexpr int kStep = 1000;
    constexpr int kLongest = 5 * kClockHz / kStep;
    for (int step = 0; step < kLongest && (kmd.read_control() & Kmd::kDone) == 0; ++step) {
      kmd.clock(kStep);
    }
    REQUIRE((kmd.read_control() & Kmd::kDone) != 0);
  }

  std::array<std::uint16_t, 0x8000> memory{};
  std::array<devices::FloppyDrive, Kmd::kDrives> units{
      devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
      devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
      devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
      devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)};
  Kmd kmd;
};

} // namespace

TEST_CASE("The KMD reads over sectors, sides and cylinders and interrupts at the end", "[kmd]") {
  auto machine = std::make_unique<Machine>();
  machine->command(0, 0, 1, 3, 9, 4 * 256);
  CHECK((machine->kmd.read_control() & Kmd::kError) == 0);
  CHECK(machine->kmd.interrupt());
  constexpr int kFirst = (3 * 2 + 1) * 10 + 8;
  for (int sector = 0; sector < 4; ++sector) {
    CHECK(machine->memory[static_cast<std::size_t>(kData / 2 + sector * 256)] == kFirst + sector);
  }
  CHECK(machine->units[0].current_cylinder() == 4);
}

TEST_CASE("The KMD writes a sector and fills it up with zeros", "[kmd]") {
  auto machine = std::make_unique<Machine>();
  machine->memory[kData / 2] = 0x1234;
  machine->memory[kData / 2 + 1] = 0x5678;
  machine->command(1, 0, 0, 7, 5, 2);
  machine->memory.fill(0xFFFF);
  machine->command(0, 0, 0, 7, 5, 256);
  CHECK(machine->memory[kData / 2] == 0x1234);
  CHECK(machine->memory[kData / 2 + 1] == 0x5678);
  CHECK(machine->memory[kData / 2 + 2] == 0);
  machine->command(0, 0, 0, 7, 6, 1);
  CHECK(machine->memory[kData / 2] == 7 * 20 + 5);
}

TEST_CASE("The KMD loads the first sector to address 0", "[kmd]") {
  auto machine = std::make_unique<Machine>();
  machine->memory.fill(0xFFFF);
  machine->kmd.write_control((15 << 1) | Kmd::kGo);
  machine->kmd.write_data(0);
  for (int step = 0; step < 20'000 && machine->kmd.busy(); ++step) {
    machine->kmd.clock(1000);
  }
  CHECK(machine->memory[0] == 0);
  CHECK(machine->memory[255] == 0);
  CHECK(machine->memory[256] == 0xFFFF);
  CHECK_FALSE(machine->kmd.interrupt());
}

TEST_CASE("The KMD reports a drive without a disk, a bad sector and a protected disk", "[kmd]") {
  auto machine = std::make_unique<Machine>();
  machine->command(0, 1, 0, 0, 1, 256);
  CHECK((machine->kmd.read_control() & Kmd::kError) != 0);
  CHECK((machine->kmd.read_data() & 0x0300) == 0x0100);
  machine->command(0, 0, 0, 0, 11, 256);
  CHECK((machine->kmd.read_data() & Kmd::kNoSector) != 0);
  machine->units[0].disk->write_protected = true;
  machine->command(1, 0, 0, 0, 1, 256);
  CHECK((machine->kmd.read_data() & Kmd::kDataError) != 0);
}

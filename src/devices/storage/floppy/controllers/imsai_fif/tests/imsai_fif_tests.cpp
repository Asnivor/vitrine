// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/imsai_fif/imsai_fif.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/imsai_dsk/imsai_dsk.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::uint16_t kDescriptor = 0x0080;
constexpr std::uint16_t kResult = kDescriptor + 1;
constexpr std::int64_t kSecond = ImsaiFif::kClockHz;

struct Computer {
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x10000);
  ImsaiFif controller{{[this](std::uint16_t address) { return memory[address]; },
                       [this](std::uint16_t address, std::uint8_t value) { memory[address] = value; }}};
  std::int64_t clock = 0;

  Computer() {
    std::vector<std::uint8_t> image(kImsaiDiskSize);
    for (std::size_t index = 0; index < image.size(); ++index) {
      image[index] = static_cast<std::uint8_t>(index + index / 128 * 7);
    }
    controller.drive(0).disk = std::make_shared<HardSectorDisk>(read_imsai_dsk(image));
  }
  void put(std::uint16_t address, std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      memory[address++] = static_cast<std::uint8_t>(byte);
    }
  }
  // Carries out the first descriptor and gives its result.
  int run() {
    memory[kResult] = 0;
    controller.write(0x00, clock);
    clock += 2 * kSecond;
    controller.run_to(clock);
    return memory[kResult];
  }
};

} // namespace

TEST_CASE("IMSAI disk: a sector goes into memory", "[imsai_fif]") {
  Computer computer;
  computer.put(kDescriptor, {0x21, 0, 0, 3, 2, 0x00, 0x40}); // read drive 0's track 3, sector 2, to &4000
  computer.controller.write(0x00, 0);
  CHECK(computer.controller.busy());
  computer.controller.run_to(20'000); // the head is still on its way
  CHECK(computer.memory[kResult] == 0);
  computer.controller.run_to(kSecond);
  CHECK_FALSE(computer.controller.busy());
  CHECK(computer.memory[kResult] == 0x01);
  const std::size_t from = (3 * 26 + 1) * 128;
  CHECK(computer.memory[0x4000] == static_cast<std::uint8_t>(from + from / 128 * 7));
  CHECK(computer.memory[0x407F] == static_cast<std::uint8_t>(from + 127 + from / 128 * 7));
  CHECK(computer.controller.drive(0).cylinder == 3);
}

TEST_CASE("IMSAI disk: writing, formatting and protecting", "[imsai_fif]") {
  Computer computer;
  computer.put(kDescriptor, {0x11, 0, 0, 10, 26, 0x00, 0x20});
  computer.memory[0x2000] = 0x5A;
  CHECK(computer.run() == 0x01);
  CHECK(computer.controller.drive(0).disk->sector(10, 0, 25)[0] == 0x5A);
  computer.controller.write(0x31, computer.clock); // protect
  CHECK(computer.run() == 0xA2);
  computer.controller.write(0x40, computer.clock);
  CHECK(computer.run() == 0x01);
  computer.memory[kDescriptor] = 0x31;
  CHECK(computer.run() == 0x01);
  CHECK(computer.controller.drive(0).disk->sector(10, 0, 25)[0] == 0xE5);
  computer.controller.write(0x21, computer.clock); // restore
  CHECK(computer.controller.drive(0).cylinder == 0);
}

TEST_CASE("IMSAI disk: a descriptor elsewhere, and what can't be done", "[imsai_fif]") {
  Computer computer;
  computer.controller.write(0x10, 0);
  computer.controller.write(0x34, 0);
  computer.controller.write(0x12, 0);
  computer.put(0x1234, {0x21, 0, 0, 0, 1, 0x00, 0x30});
  computer.controller.write(0x00, 0);
  computer.controller.run_to(kSecond);
  CHECK(computer.memory[0x1235] == 0x01);
  computer.controller.reset(); // and it is at &0080 again

  computer.put(kDescriptor, {0x22, 0, 0, 0, 1, 0x00, 0x30}); // a drive with nothing in it
  CHECK((computer.run() & 0xF0) == 0xA0);
  computer.put(kDescriptor, {0x21, 0, 0, 77, 1});
  CHECK(computer.run() > 0x01);
  computer.put(kDescriptor, {0x21, 0, 0, 0, 27});
  CHECK(computer.run() > 0x01);
  CHECK_THROWS_AS(read_imsai_dsk(std::vector<std::uint8_t>(1000)), DiskFormatError);
}

TEST_CASE("IMSAI disk: execution follows the first descriptor that was started", "[imsai_fif]") {
  Computer computer;
  computer.put(kDescriptor, {0x21, 0, 0, 0, 1, 0x00, 0x40});
  computer.put(0x1000, {0x21, 0, 0, 0, 1, 0x00, 0x41});
  computer.controller.write(0x01, computer.clock); // start descriptor 1
  computer.controller.write(0x00, computer.clock); // descriptor 0 waits behind it
  CHECK(computer.controller.busy());
  computer.controller.run_to(kSecond);
  CHECK(computer.controller.busy() == false);
  CHECK(computer.memory[kDescriptor + 1] == 0x01);
  CHECK(computer.memory[0x1001] == 0x01);
}

TEST_CASE("IMSAI disk: protection masks each selected drive bit", "[imsai_fif]") {
  Computer computer;
  std::vector<std::uint8_t> image(kImsaiDiskSize);
  computer.controller.drive(2).disk = std::make_shared<HardSectorDisk>(read_imsai_dsk(image));
  computer.controller.write(0x35, computer.clock); // protect drives 0 and 2
  computer.put(kDescriptor, {0x11, 0, 0, 0, 1, 0x00, 0x20});
  CHECK(computer.run() == 0xA2);
  computer.memory[kDescriptor] = 0x14;
  CHECK(computer.run() == 0xA2);
  computer.controller.write(0x41, computer.clock); // unprotect drive 0 only
  computer.memory[kDescriptor] = 0x11;
  CHECK(computer.run() == 0x01);
  computer.memory[kDescriptor] = 0x14;
  CHECK(computer.run() == 0xA2);
}

TEST_CASE("IMSAI disk: restore returns selected heads and counts their steps", "[imsai_fif]") {
  Computer computer;
  computer.put(kDescriptor, {0x41, 0, 0, 5, 1, 0x00, 0x20});
  CHECK(computer.run() == 0x01);
  CHECK(computer.controller.drive(0).cylinder == 5);
  CHECK(computer.controller.drive(0).steps == 5);
  computer.controller.write(0x21, computer.clock); // restore drive 0
  CHECK(computer.controller.drive(0).cylinder == 0);
  CHECK(computer.controller.drive(0).steps == 10);
}

TEST_CASE("IMSAI disk: an operation continues after its saved state", "[imsai_fif]") {
  Computer computer;
  computer.put(kDescriptor, {0x21, 0, 0, 1, 1, 0x00, 0x40});
  computer.controller.write(0x00, computer.clock);
  computer.controller.run_to(3 * kSecond / 1000);
  CHECK(computer.memory[kResult] == 0);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  computer.controller.sync_state(writer);
  Computer other;
  other.clock = computer.clock;
  other.put(kDescriptor, {0x21, 0, 0, 1, 1, 0x00, 0x40});
  auto reader = vitrine::emu::StateArchive::reader(state);
  other.controller.sync_state(reader);
  computer.controller.run_to(kSecond);
  other.controller.run_to(kSecond);
  CHECK(computer.controller.busy() == false);
  CHECK(other.controller.busy() == false);
  CHECK(computer.memory[kResult] == 0x01);
  CHECK(other.memory[kResult] == 0x01);
  CHECK(computer.controller.drive(0).cylinder == 1);
  CHECK(other.controller.drive(0).cylinder == 1);
}

TEST_CASE("IMSAI disk: a descriptor address has low and high bytes", "[imsai_fif]") {
  Computer computer;
  computer.controller.write(0x1C, 0); // descriptor 12
  computer.controller.write(0x34, 0); // low byte 34h
  computer.controller.write(0x12, 0); // high byte 12h
  computer.put(0x1234, {0x21, 0, 0, 0, 1, 0x00, 0x30});
  computer.controller.write(0x0C, 0);
  computer.controller.run_to(kSecond);
  CHECK(computer.memory[0x1235] == 0x01);
  computer.controller.reset();
  computer.put(kDescriptor, {0x21, 0, 0, 0, 1, 0x00, 0x30});
  CHECK(computer.run() == 0x01);
}

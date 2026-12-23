// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/k1801vp128/k1801vp128.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using namespace vitrine::devices;

constexpr int kHz = 6'000'000;
constexpr int kPoll = 60;
constexpr std::uint16_t kOn = K1801Vp128::kMotor | 1;

// A controller with one disk of ten sectors a track, driven as the BK's disk ROM drives it.
struct Machine {
  FloppyDrive first{FloppyDriveProfile::kFloppy525};
  FloppyDrive second{FloppyDriveProfile::kFloppy525};
  K1801Vp128 chip;
  std::int64_t now = 0;

  Machine() {
    std::vector<std::uint8_t> image(819200);
    for (std::size_t index = 0; index < image.size(); ++index) {
      image[index] = static_cast<std::uint8_t>(index * 7 + index / 512);
    }
    const DiskGeometry geometry{80, 2, 10, 512, 1, 36, 32};
    first.disk = std::make_shared<FluxDisk>(load_disk_image(image, &geometry));
    chip.connect(std::array{&first, &second}, kHz);
    chip.write_control(kOn, now);
    now += kHz;
  }

  bool wait(int status) {
    for (int tries = 0; tries < 2 * kHz / 5 / kPoll; ++tries) {
      now += kPoll;
      if ((chip.read_status(now) & status) != 0) {
        return true;
      }
    }
    return false;
  }
  int word() {
    REQUIRE(wait(K1801Vp128::kTransfer));
    return chip.read_data(now);
  }
  void find_mark() {
    chip.write_control(kOn | K1801Vp128::kFindMark, now);
    now += kPoll;
    chip.write_control(kOn, now);
  }
  // Passes the head over sectors until the one numbered `sector` has given its ID.
  void find_sector(int sector) {
    for (int tries = 0; tries < 40; ++tries) {
      find_mark();
      if (word() != 0xA1A1 || word() != 0xA1FE) {
        continue;
      }
      static_cast<void>(word());
      if ((word() >> 8) == sector) {
        static_cast<void>(word());
        CHECK((chip.read_status(now) & K1801Vp128::kCrc) != 0);
        return;
      }
    }
    FAIL("no such sector");
  }
  void hand_over(int value) {
    REQUIRE(wait(K1801Vp128::kTransfer));
    chip.write_data(static_cast<std::uint16_t>(value), now);
  }
};

} // namespace

TEST_CASE("1801VP1-128 reads a sector", "[k1801vp128]") {
  Machine machine;
  CHECK((machine.chip.read_status(machine.now) & K1801Vp128::kReady) != 0);
  CHECK((machine.chip.read_status(machine.now) & K1801Vp128::kTrack0) != 0);
  CHECK(machine.wait(K1801Vp128::kIndex));
  machine.find_sector(3);
  machine.find_mark();
  CHECK(machine.word() == 0xA1A1);
  CHECK(machine.word() == 0xA1FB);
  for (int index = 1024; index < 1024 + 512; index += 2) {
    const auto byte = [](int at) { return static_cast<std::uint8_t>(at * 7 + at / 512); };
    REQUIRE(machine.word() == ((byte(index) << 8) | byte(index + 1)));
  }
  CHECK((machine.chip.read_status(machine.now) & K1801Vp128::kCrc) == 0);
  static_cast<void>(machine.word());
  CHECK((machine.chip.read_status(machine.now) & K1801Vp128::kCrc) != 0);
}

TEST_CASE("1801VP1-128 steps and selects", "[k1801vp128]") {
  Machine machine;
  machine.chip.write_control(kOn | K1801Vp128::kStep | K1801Vp128::kInward, machine.now);
  CHECK(machine.first.current_cylinder() == 1);
  CHECK(machine.second.current_cylinder() == 0);
  CHECK((machine.chip.read_status(machine.now) & K1801Vp128::kTrack0) == 0);
  machine.chip.write_control(kOn | K1801Vp128::kStep, machine.now);
  CHECK(machine.first.current_cylinder() == 0);
  machine.chip.write_control(0, machine.now);
  CHECK(machine.chip.read_status(machine.now) == 0);
}

TEST_CASE("1801VP1-128 writes a sector", "[k1801vp128]") {
  Machine machine;
  machine.find_sector(5);
  // The gap, zeros, three marks and the data mark, 256 words, the CRC, and a word of gap.
  machine.chip.write_data(0x4E4E, machine.now);
  for (int count = 0; count < 10; ++count) {
    machine.hand_over(0x4E4E);
  }
  for (int count = 0; count < 6; ++count) {
    machine.hand_over(0);
  }
  machine.hand_over(0xA1A1);
  machine.chip.write_control(kOn | K1801Vp128::kWriteMark, machine.now);
  machine.hand_over(0xFBA1);
  machine.hand_over(0);
  machine.chip.write_control(kOn, machine.now);
  for (int index = 1; index < 256; ++index) {
    machine.hand_over(index * 0x0101);
  }
  REQUIRE(machine.wait(K1801Vp128::kCrc));
  machine.chip.write_data(0x4E4E, machine.now);
  REQUIRE(machine.wait(K1801Vp128::kTransfer));
  static_cast<void>(machine.chip.read_data(machine.now));

  WeakBitRng random;
  const auto sectors = mfm_format::decode_sectors(*machine.first.disk->track(0, 0), random);
  REQUIRE(sectors.size() == 10);
  CHECK(machine.first.disk->has_writes());
  for (const auto& sector : sectors) {
    INFO("sector " << static_cast<int>(sector.r));
    CHECK(sector.id_crc_ok);
    CHECK(sector.data_crc_ok);
    if (sector.r == 5) {
      REQUIRE(sector.data.size() == 512);
      for (std::size_t index = 0; index < sector.data.size(); ++index) {
        REQUIRE(sector.data[index] == index / 2);
      }
    }
  }
}

TEST_CASE("1801VP1-128 decodes four drives on the UKNC's board", "[k1801vp128]") {
  std::vector<FloppyDrive> drives(K1801Vp128::kMostDrives, FloppyDrive(FloppyDriveProfile::kFloppy525));
  std::array<FloppyDrive*, K1801Vp128::kMostDrives> list{};
  for (std::size_t index = 0; index < list.size(); ++index) {
    list[index] = &drives[index];
  }
  K1801Vp128 chip;
  chip.connect(list, kHz, K1801Vp128::Wiring::Decoded);
  std::int64_t now = 0;
  const auto steps = [&] {
    std::vector<int> out;
    for (const FloppyDrive& drive : drives) {
      out.push_back(drive.current_cylinder());
    }
    return out;
  };
  constexpr std::uint16_t kStepIn = K1801Vp128::kMotor | K1801Vp128::kInward | K1801Vp128::kStep;
  for (int number = 0; number < 4; ++number) {
    for (int count = 0; count <= number; ++count) {
      now += kHz / 50;
      chip.write_control(static_cast<std::uint16_t>(kStepIn | K1801Vp128::kSelectDrive | (3 - number)), now);
    }
  }
  CHECK(steps() == std::vector<int>{1, 2, 3, 4});
  // without bit 10 the number doesn't count: the last drive stays
  now += kHz / 50;
  chip.write_control(kStepIn | 3, now);
  CHECK(steps() == std::vector<int>{1, 2, 3, 5});
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The commands are those of the Powertran Cortex's boot program.

#include "devices/storage/floppy/controllers/tms9909/tms9909.h"
#include "devices/storage/floppy/formats/cortex_dsk/cortex_dsk.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <vector>

namespace {

using namespace vitrine::devices;

constexpr int kClockHz = 3'000'000;
constexpr int kDone = 0xFF;

struct Memory final : Tms9909::Dma {
  std::vector<std::uint8_t> bytes;
  std::size_t given = 0;
  std::size_t room = 1'000'000;

  bool to_memory(std::uint8_t value) override {
    if (bytes.size() >= room) {
      return false;
    }
    bytes.push_back(value);
    return true;
  }
  std::optional<std::uint8_t> from_memory() override {
    return given < bytes.size() ? std::optional(bytes[given++]) : std::nullopt;
  }
};

struct Unit {
  Memory memory;
  Tms9909 chip{memory};
  FloppyDrive drive{FloppyDriveProfile::kFloppy525};
  std::vector<std::uint8_t> image;
  bool fm;

  explicit Unit(bool single_density) : fm(single_density) {
    image.resize(std::size_t{40} * 16 * (fm ? 128 : 256));
    for (std::size_t index = 0; index < image.size(); ++index) {
      image[index] = static_cast<std::uint8_t>(index * 5 + index / 256);
    }
    drive.disk = std::make_shared<FluxDisk>(flux_from_cortex(image));
    drive.motor_on = true;
    chip.drives = {&drive, nullptr, nullptr, nullptr};
    chip.configure_timing(kClockHz);
    for (int millisecond = 0; millisecond < 1000; ++millisecond) {
      chip.clock(kClockHz / 1000); // up to speed
    }
    chip.set_ready(true);
    command({0x20});
    command({0x41, 0x15, 0x11, 0x47, 0x64, 0x46, 0x00, 0xA5});
  }
  void put(std::initializer_list<int> bytes) {
    int address = 0;
    for (const int byte : bytes) {
      chip.write(address++, static_cast<std::uint8_t>(byte));
    }
  }
  int command(std::initializer_list<int> bytes) {
    put(bytes);
    for (int step = 0; step < 100'000 && !chip.interrupt(); ++step) {
      chip.clock(100);
    }
    REQUIRE(chip.interrupt());
    chip.write(0, 0);
    CHECK_FALSE(chip.interrupt());
    return chip.read(0);
  }
  int transfer(int kind, int track, int sector, int count) {
    if (fm) {
      put({0xC0, 0xFF, 0x00, 0x06});
      put({0x30, 0xC7, 0xFE, track, 0, sector, 0, 0xA5});
      return command({kind, 0x50, 0x81, count, track, 0xC7, 0xFB, 0x6B});
    }
    put({0xC0, 0xFF, 0x00, 0x0C});
    put({0x30, 0x0A, 0xA1, track, 0, sector, 1, 0xE7});
    return command({kind, 0xA1, 0x03, count, track, 0x0A, 0xA1, 0xF6});
  }
  std::vector<std::uint8_t> expected(int track, int sector, int count) const {
    const std::size_t size = fm ? 128 : 256;
    const auto from = image.begin() + static_cast<std::ptrdiff_t>((static_cast<std::size_t>(track) * 16 +
                                                                   static_cast<std::size_t>(sector - 1)) * size);
    return {from, from + static_cast<std::ptrdiff_t>(size) * count};
  }
};

} // namespace

TEST_CASE("TMS9909: sectors are found and read in both densities", "[tms9909]") {
  for (const bool fm : {false, true}) {
    CAPTURE(fm);
    Unit unit(fm);
    CHECK(unit.transfer(0x88, 5, 3, 4) == kDone);
    CHECK(unit.memory.bytes == unit.expected(5, 3, 4));
    CHECK(unit.drive.current_cylinder() == 5);
    CHECK(unit.transfer(0x88, 5, 17, 1) == 0xEC); // there is no such sector
  }
}

TEST_CASE("TMS9909: what is written is read back", "[tms9909]") {
  for (const bool fm : {false, true}) {
    CAPTURE(fm);
    Unit unit(fm);
    const std::size_t size = fm ? 128 : 256;
    std::vector<std::uint8_t> data(2 * size);
    for (std::size_t index = 0; index < data.size(); ++index) {
      data[index] = static_cast<std::uint8_t>(0xFF - index * 3);
    }
    unit.memory.bytes = data;
    CHECK(unit.transfer(0x98, 2, 7, 2) == kDone);
    unit.memory.bytes.clear();
    CHECK(unit.transfer(0x88, 2, 7, 2) == kDone);
    CHECK(unit.memory.bytes == data);
    unit.memory.bytes.clear();
    CHECK(unit.transfer(0x88, 2, 9, 1) == kDone);
    CHECK(unit.memory.bytes == unit.expected(2, 9, 1));

    unit.drive.disk->write_protected = true;
    CHECK(unit.transfer(0x98, 2, 7, 1) == 0xFD);
  }
}

TEST_CASE("TMS9909: a transfer that isn't answered ends with an error", "[tms9909]") {
  Unit unit(false);
  unit.memory.room = 100;
  CHECK(unit.transfer(0x88, 0, 1, 1) == 0xAE); // the handshake's bit is low
  CHECK(unit.memory.bytes.size() == 100);
}

TEST_CASE("TMS9909: a track is formatted from its fields' descriptions", "[tms9909]") {
  Unit unit(false);
  std::vector<std::uint8_t>& bytes = unit.memory.bytes;
  const auto add = [&](std::initializer_list<int> values) {
    for (const int value : values) {
      bytes.push_back(static_cast<std::uint8_t>(value));
    }
  };
  // A gap and synchronisation are fields whose mark is a byte like the rest.
  add({0x40, 60, 0x00, 0xFF, 0xFF});
  for (int sector = 1; sector <= 16; ++sector) {
    add({0x40, 12, 0xFF, 0x00, 0x00});
    add({0xA0, 7, 0x0A, 0xA1, 0, 1, 0, sector, 1});
    add({0x40, 22, 0x00, 0xFF, 0xFF});
    add({0x40, 12, 0xFF, 0x00, 0x00});
    add({0xE1, 3, 0x0A, 0xA1, 0xE5});
    add({0x40, 60, 0x00, 0xFF, 0xFF});
  }
  add({0x4F, 0xFF, 0x00, 0xFF, 0xFF});
  CHECK(unit.command({0xA8, 0xA0, 0, 0, 1}) == kDone);
  bytes.clear();
  CHECK(unit.transfer(0x88, 1, 16, 1) == kDone);
  CHECK(bytes == std::vector<std::uint8_t>(256, 0xE5));
}

TEST_CASE("TMS9909: a drive without rates, or without track 0", "[tms9909]") {
  Unit unit(false);
  CHECK(unit.command({0x41, 0x15, 0x11, 0x47, 0x64, 0x46, 0x00, 0x00}) == 0xC4);
  CHECK(unit.command({0x42, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0xA5}) == 0xC9);
}

TEST_CASE("TMS9909: reset clears the operation but keeps the interrupt asserted", "[tms9909]") {
  Unit unit(false);
  unit.chip.write(0, 0x20);

  CHECK(unit.chip.read(0) == kDone);
  CHECK(unit.chip.interrupt());
  CHECK_FALSE(unit.chip.busy());
  CHECK(unit.chip.selected() == -1);

  unit.chip.write(0, 0x00);
  CHECK_FALSE(unit.chip.interrupt());
}

TEST_CASE("TMS9909: abort raises an interrupt and clear interrupt lowers it", "[tms9909]") {
  Unit unit(false);
  unit.chip.write(0, 0x10);
  CHECK(unit.chip.interrupt());

  unit.chip.write(0, 0x00);
  CHECK_FALSE(unit.chip.interrupt());
}

TEST_CASE("TMS9909: a zero record count is handled as one record", "[tms9909]") {
  Unit unit(false);
  CHECK(unit.transfer(0x88, 3, 4, 0) == kDone);
  CHECK(unit.memory.bytes == unit.expected(3, 4, 1));
}

TEST_CASE("TMS9909: a multi-record transfer advances the selected sector", "[tms9909]") {
  Unit unit(false);
  CHECK(unit.transfer(0x88, 2, 7, 2) == kDone);

  // The sector's ID register starts at 7 and record_done increments it once to 8.
  CHECK(unit.chip.read(5) == 8);
}

TEST_CASE("TMS9909: an out-of-range sector has the no-ID status", "[tms9909]") {
  Unit unit(false);
  CHECK(unit.transfer(0x88, 5, 17, 1) == 0xEC);
}

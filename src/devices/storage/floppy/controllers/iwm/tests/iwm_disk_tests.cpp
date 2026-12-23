// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/iwm/iwm.h"
#include "devices/storage/floppy/drives/apple/apple_drives.h"
#include "devices/storage/floppy/formats/apple/apple_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace vitrine;
using devices::apple_disk::Image;
using devices::apple_disk::Medium;

namespace {

// The IWM with one drive of each size, and a processor that polls it.
struct Board final : devices::IwmDrive, devices::IwmBusClock {
  std::vector<std::uint8_t> sectors35 = std::vector<std::uint8_t>(819'200);
  std::vector<std::uint8_t> sectors525 = std::vector<std::uint8_t>(143'360);
  Image image35, image525;
  devices::AppleDrive35 drive35;
  devices::AppleDrive525 drive525;
  devices::Iwm iwm{2, this}; // times are in half clocks of FCLK
  bool small = false;        // the 3.5" drive is selected
  std::uint64_t now = 1000;

  explicit Board(bool use_small) : small(use_small) {
    for (std::size_t at = 0; at < sectors35.size(); ++at) {
      sectors35[at] = static_cast<std::uint8_t>(at * 13 + at / 512);
    }
    for (std::size_t at = 0; at < sectors525.size(); ++at) {
      sectors525[at] = static_cast<std::uint8_t>(at * 11 + at / 256);
    }
    image35 = Image::load(sectors35, "po", Medium::Inch35);
    image525 = Image::load(sectors525, "po");
    drive35.set_image(&image35, now);
    drive525.set_image(&image525, now);
    iwm.connect(0, this, now);
    iwm.reset(now);
  }

  std::uint64_t next_flux(std::uint64_t time, std::uint64_t limit) override {
    std::uint64_t at = 0;
    const bool found = small ? drive35.next_flux(time - 1, limit, at) : drive525.next_flux(time - 1, limit, at);
    return found ? at : kNever;
  }
  void begin_write(std::uint64_t) override {}
  void write_cell(std::uint64_t time, bool flux) override {
    small ? drive35.write_bit(time, flux) : drive525.write_bit(time, flux);
  }
  void end_write(std::uint64_t) override { small ? drive35.end_write() : drive525.end_write(); }
  bool sense(std::uint64_t time) override { return small ? drive35.sense(time) : drive525.write_protected(); }
  void set_phases(std::uint64_t time, std::uint8_t phases) override {
    if (small) {
      drive35.set_phases(phases, time);
    } else {
      drive525.set_phases(phases);
    }
  }
  void set_enabled(std::uint64_t time, bool enabled) override { drive525.set_enabled(enabled && !small, time); }
  // A steady Q3 at a seventh of the clock.
  std::uint64_t after(std::uint64_t time, unsigned count) override { return (time / 7 + count) * 7; }

  std::uint8_t read(int address, int clocks = 28) {
    now += static_cast<std::uint64_t>(clocks);
    return iwm.read(address, now);
  }
  void write(int address, std::uint8_t value, int clocks = 28) {
    now += static_cast<std::uint64_t>(clocks);
    iwm.write(address, value, now);
  }
  void set_mode(std::uint8_t mode) {
    read(0x8);
    read(0xD);
    write(0xF, mode);
    read(0xE);
    read(0xC);
  }
  void command35(unsigned address) {
    drive35.set_head_select((address & 8) != 0);
    for (int line = 0; line < 3; ++line) {
      read(line * 2 + static_cast<int>((address >> line) & 1));
    }
    read(7);
    read(6);
  }
  std::uint8_t next_byte(int clocks) {
    for (int tries = 0; tries < 20000; ++tries) {
      const std::uint8_t value = read(0xC, clocks);
      if ((value & 0x80) != 0) {
        now += 56; // the program stores it, by when the next byte's first bits have replaced it
        return value;
      }
    }
    return 0;
  }
  // Reads until the three bytes of a mark have gone by. False if they do not come within a turn or so.
  bool find(std::uint8_t third, int clocks) {
    std::uint8_t first = 0, second = 0;
    for (int count = 0; count < 20000; ++count) {
      const std::uint8_t value = next_byte(clocks);
      if (first == 0xD5 && second == 0xAA && value == third) {
        return true;
      }
      first = second;
      second = value;
    }
    return false;
  }
};

} // namespace

TEST_CASE("IWM: a 3.5-inch disk's address fields are read in fast asynchronous mode", "[iwm][apple2gs]") {
  Board board(true);
  board.set_mode(0x0F);
  board.read(0x9);
  board.command35(0x2); // motor on
  board.command35(0x0); // inwards
  board.command35(0x1); // one step
  CHECK(board.drive35.cylinder() == 1);
  CHECK((board.read(0xD) & 0x2F) == 0x2F); // the status register: motor on, and the mode
  board.read(0xC);
  unsigned sectors = 0;
  for (int field = 0; field < 12; ++field) {
    REQUIRE(board.find(0x96, 36));
    CHECK(board.next_byte(36) == 0x97); // cylinder 1
    const std::uint8_t sector = board.next_byte(36);
    for (unsigned number = 0; number < 12; ++number) {
      constexpr std::uint8_t kCodes[12] = {0x96, 0x97, 0x9A, 0x9B, 0x9D, 0x9E, 0x9F, 0xA6, 0xA7, 0xAB, 0xAC, 0xAD};
      sectors |= sector == kCodes[number] ? 1u << number : 0u;
    }
  }
  CHECK(sectors == 0xFFF);
}

TEST_CASE("IWM: a 5.25-inch disk is read in synchronous mode by a loop of seven cycles", "[iwm][apple2gs]") {
  Board board(false);
  board.read(0x9);
  for (int field = 0; field < 16; ++field) {
    REQUIRE(board.find(0x96, 98));
    CHECK(board.next_byte(98) == 0xFF); // volume 254, as 4-and-4
    CHECK(board.next_byte(98) == 0xFE);
    CHECK(board.next_byte(98) == 0xAA); // track 0
  }
  // The motor runs on for a second after it is switched off.
  board.read(0x8);
  CHECK(board.drive525.turning());
  board.read(0x8, 10'000'000);
  CHECK(board.drive525.turning());
  board.read(0x8, 10'000'000);
  CHECK_FALSE(board.drive525.turning());
}

TEST_CASE("IWM: bytes written with the asynchronous handshake read back", "[iwm][apple2gs]") {
  Board board(true);
  board.set_mode(0x0F);
  board.read(0x9);
  board.command35(0x2);
  board.read(0xD);
  board.write(0xF, 0xFF);
  // Four self-synchronising bytes, ten cells each, in five bytes of eight; twice.
  const std::uint8_t pattern[] = {0x3F, 0xCF, 0xF3, 0xFC, 0xFF, 0x3F, 0xCF, 0xF3, 0xFC, 0xFF,
                                  0xD5, 0xAA, 0xBB, 0x96, 0xEB, 0xFD, 0xAE, 0xFF, 0xFF};
  for (const std::uint8_t value : pattern) {
    int tries = 0;
    while ((board.read(0xC) & 0x80) == 0 && tries < 100) {
      ++tries;
    }
    REQUIRE(tries < 100);
    board.write(0xD, value);
  }
  while ((board.read(0xC) & 0x40) != 0) {
  }
  board.read(0xE);
  REQUIRE(board.find(0xBB, 36));
  CHECK(board.next_byte(36) == 0x96);
  CHECK(board.next_byte(36) == 0xEB);
  CHECK(board.next_byte(36) == 0xFD);
  CHECK(board.next_byte(36) == 0xAE);
}

TEST_CASE("IWM: bytes written every 32 cycles in synchronous mode read back", "[iwm][apple2gs]") {
  Board board(false);
  board.read(0x9);
  REQUIRE(board.find(0x96, 98));
  board.read(0xD);
  board.write(0xF, 0xFF);
  board.read(0xC);
  for (int count = 0; count < 8; ++count) { // self-synchronising bytes take 40 cycles
    board.write(0xD, 0xFF, 560 - 56);
    board.read(0xC, 56);
  }
  const std::uint8_t pattern[] = {0xD5, 0xAA, 0xBB, 0x96, 0xEB, 0xFD, 0xAE, 0xFF, 0xFF};
  int clocks = 560;
  for (const std::uint8_t value : pattern) {
    board.write(0xD, value, clocks - 56);
    board.read(0xC, 56);
    clocks = 448;
  }
  board.read(0xE);
  REQUIRE(board.find(0xBB, 98));
  CHECK(board.next_byte(98) == 0x96);
  CHECK(board.next_byte(98) == 0xEB);
  CHECK(board.next_byte(98) == 0xFD);
  CHECK(board.next_byte(98) == 0xAE);
}

TEST_CASE("IWM: a saved state continues identically", "[iwm][apple2gs]") {
  Board board(false);
  board.read(0x9);
  board.read(0xC, 123'456);
  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  board.iwm.sync_state(writer);
  board.drive525.sync_state(writer);
  const std::uint64_t saved = board.now;
  std::vector<std::uint8_t> expected, actual;
  for (int count = 0; count < 500; ++count) {
    expected.push_back(board.read(0xC, 98));
  }
  auto reader = emu::StateArchive::reader(state);
  board.iwm.sync_state(reader);
  board.drive525.sync_state(reader);
  board.now = saved;
  for (int count = 0; count < 500; ++count) {
    actual.push_back(board.read(0xC, 98));
  }
  CHECK(actual == expected);
}

TEST_CASE("Apple 5.25-inch drive: phase 1 raises the write-protect line and stops writing", "[iwm]") {
  Image image = Image::load(std::vector<std::uint8_t>(143'360), "po");
  devices::AppleDrive525 drive;
  drive.set_image(&image, 0);
  drive.set_enabled(true, 0);
  CHECK_FALSE(drive.write_protected());
  const auto before = image.track(0)->bytes;
  drive.set_phases(0x0A);
  CHECK(drive.write_protected());
  for (std::uint64_t bit = 0; bit < 64; ++bit) {
    drive.write_bit(1000 + bit * 56, true);
  }
  CHECK(image.track(0)->bytes == before);
  drive.set_phases(0x01);
  CHECK_FALSE(drive.write_protected());
}

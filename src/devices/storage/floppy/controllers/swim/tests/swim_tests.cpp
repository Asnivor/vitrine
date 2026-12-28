// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/swim/swim.h"
#include "devices/storage/floppy/drives/sony35/sony35.h"
#include "devices/storage/floppy/formats/mac/mac_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::uint32_t kClock = 15667200;
constexpr std::size_t kHighDensityBytes = 1474560;
constexpr std::size_t kSectorBytes = 512;

// The ISM's registers, and bits of its mode.
constexpr int kData = 0;
constexpr int kMark = 1;
constexpr int kCrc = 2;
constexpr int kError = 2;
constexpr int kParameter = 3;
constexpr int kPhases = 4;
constexpr int kSetup = 5;
constexpr int kClear = 6;
constexpr int kSet = 7;
constexpr int kHandshake = 7;
constexpr std::uint8_t kFifo = 0x01;
constexpr std::uint8_t kFirstDrive = 0x02;
constexpr std::uint8_t kAction = 0x08;
constexpr std::uint8_t kWriteMode = 0x10;
constexpr std::uint8_t kIsm = 0x40;
constexpr std::uint8_t kMotor = 0x80;

// A SuperDrive with a 1.44 MB disk on a SWIM, and a processor that polls it.
struct Board {
  std::vector<std::uint8_t> image = std::vector<std::uint8_t>(kHighDensityBytes);
  std::shared_ptr<MacDisk> disk;
  Sony35Drive drive{Sony35Drive::Model::kSuperDrive, kClock};
  Swim swim;
  std::uint64_t now = 1000;

  Board() {
    for (std::size_t at = 0; at < image.size(); ++at) {
      image[at] = static_cast<std::uint8_t>(at * 7 + at / kSectorBytes);
    }
    disk = std::make_shared<MacDisk>(load_mac_disk(image, true));
    drive.insert(std::shared_ptr<SonyDisk>(disk, &disk->disk), now);
    swim.connect(0, &drive, now);
    swim.reset(now);
  }

  std::uint8_t read(int reg) {
    now += 12;
    return swim.read(reg, now);
  }
  void write(int reg, std::uint8_t value) {
    now += 12;
    swim.write(reg, value, now);
  }
  void switch_to_ism() {
    write(15, 0x57);
    write(15, 0x17);
    write(15, 0x57);
    write(15, 0x57);
  }
  // A drive's register is SEL above three phase lines, and a command's strobe the fourth.
  void command(int reg) {
    drive.set_select((reg & 8) != 0);
    write(kPhases, static_cast<std::uint8_t>(0xf0 | (reg & 7)));
    write(kPhases, static_cast<std::uint8_t>(0xf8 | (reg & 7)));
    write(kPhases, static_cast<std::uint8_t>(0xf0 | (reg & 7)));
  }
  // MFM of 2, 3 and 4 microseconds between reversals, in half clocks.
  void set_parameters() {
    write(kClear, 0); // the parameters from the first
    for (const int value : {25, 65, 43, 43, 28, 28, 28, 28, 43, 43, 28, 28, 0, 27, 0, 59}) {
      write(kParameter, static_cast<std::uint8_t>(value));
    }
  }
  void start_drive() {
    switch_to_ism();
    write(kSet, kMotor | kFirstDrive);
    constexpr int kMfmOn = 9;
    constexpr int kMotorOn = 2;
    command(kMfmOn);
    command(kMotorOn);
    drive.set_select(false);
    set_parameters();
    write(kSetup, 0x20);
    now += kClock;
    swim.sync(now);
  }
  void start_reading() {
    write(kClear, kAction | kWriteMode);
    write(kSet, kFifo);
    write(kClear, kFifo);
    read(kError);
    write(kSet, kAction);
  }
  // The next byte off the disk, or -1 if none comes; with 0x100 if it is a mark.
  int next(bool& crc_good) {
    for (int tries = 0; tries < 200000; ++tries) {
      const std::uint8_t handshake = read(kHandshake);
      if ((handshake & 0x80) != 0) {
        const bool two = (handshake & 0x40) != 0;
        const bool mark = !two && (handshake & 0x01) != 0;
        crc_good = !two && (handshake & 0x02) == 0;
        return read(kMark) | (mark ? 0x100 : 0);
      }
    }
    return -1;
  }
  // To just after a header's CRC.
  bool find_header(int sector) {
    bool good = false;
    for (int tries = 0; tries < 60; ++tries) {
      start_reading();
      int value = next(good);
      while ((value & 0x100) != 0) {
        value = next(good);
      }
      if (value != 0xfe) {
        continue;
      }
      const int cylinder = next(good);
      const int side = next(good);
      const int number = next(good);
      next(good);
      next(good);
      next(good);
      if (good && cylinder == 0 && side == 0 && number == sector) {
        return true;
      }
    }
    return false;
  }
  std::vector<std::uint8_t> read_sector(int sector) {
    bool good = false;
    std::vector<std::uint8_t> data;
    if (!find_header(sector)) {
      return data;
    }
    start_reading();
    int value = next(good);
    while ((value & 0x100) != 0) {
      value = next(good);
    }
    CHECK(value == 0xfb);
    for (std::size_t i = 0; i < kSectorBytes; ++i) {
      data.push_back(static_cast<std::uint8_t>(next(good)));
    }
    next(good);
    next(good);
    CHECK(good);
    CHECK(swim.error() == 0);
    return data;
  }
  void put(int reg, std::uint8_t value) {
    for (int tries = 0; tries < 1000 && (read(kHandshake) & 0x80) == 0; ++tries) {
    }
    write(reg, value);
  }
};

std::vector<std::uint8_t> sector_of(const std::vector<std::uint8_t>& image, int sector) {
  const auto from = image.begin() + static_cast<std::ptrdiff_t>(kSectorBytes) * (sector - 1);
  return {from, from + static_cast<std::ptrdiff_t>(kSectorBytes)};
}

} // namespace

TEST_CASE("SWIM: an IWM until four writes of the mode", "[swim]") {
  Board board;
  CHECK_FALSE(board.swim.ism());
  board.write(15, 0x57);
  board.write(15, 0x17);
  board.write(15, 0x17); // not it
  board.write(15, 0x57);
  CHECK_FALSE(board.swim.ism());
  board.switch_to_ism();
  CHECK(board.swim.ism());
  board.write(kPhases, 0xf5);
  CHECK(board.read(kPhases) == 0xf5);
  board.write(kClear, 0);
  board.write(kParameter, 1);
  board.write(kParameter, 2);
  board.write(kClear, 0);
  CHECK(board.read(kParameter) == 1);
  CHECK(board.read(kParameter) == 2);
  board.write(kClear, kIsm);
  CHECK_FALSE(board.swim.ism());
}

TEST_CASE("SWIM: the FIFO holds two, and says what went wrong first", "[swim]") {
  Board board;
  board.switch_to_ism();
  board.write(kSet, kWriteMode);
  CHECK((board.read(kHandshake) & 0xc0) == 0xc0);
  board.write(kData, 1);
  CHECK((board.read(kHandshake) & 0xc0) == 0x80);
  board.write(kData, 2);
  CHECK((board.read(kHandshake) & 0xc0) == 0);
  board.write(kData, 3);
  CHECK((board.read(kHandshake) & 0x20) != 0);
  CHECK(board.read(kError) == 0x04);
  CHECK(board.read(kError) == 0);
  CHECK(board.read(kMark) == 1);
  CHECK(board.read(kMark) == 2);
}

TEST_CASE("SWIM: reads and writes a 1.44 MB disk's sectors, and a state repeats it", "[swim]") {
  Board board;
  board.start_drive();
  CHECK(board.read_sector(3) == sector_of(board.image, 3));
  CHECK(board.read_sector(18) == sector_of(board.image, 18));

  // another sector 5, its data field in the place of the old one
  REQUIRE(board.find_header(5));
  board.now += static_cast<std::uint64_t>(kClock) * 16 / 1000000 * 20; // into the gap
  board.write(kClear, kAction);
  board.read(kError); // the bytes that nobody took
  board.write(kSet, kFifo | kWriteMode);
  board.write(kClear, kFifo);
  board.write(kData, 0);
  board.write(kData, 0);
  board.write(kSet, kAction);
  for (int i = 0; i < 12; ++i) {
    board.put(kData, 0);
  }
  for (int i = 0; i < 3; ++i) {
    board.put(kMark, 0xa1);
  }
  board.put(kData, 0xfb);
  std::vector<std::uint8_t> fresh(kSectorBytes);
  for (std::size_t i = 0; i < fresh.size(); ++i) {
    fresh[i] = static_cast<std::uint8_t>(i * 5 + 3);
    board.put(kData, fresh[i]);
  }
  board.put(kCrc, 0);
  board.put(kData, 0x4e);
  board.put(kData, 0x4e);
  board.put(kData, 0x4e);
  CHECK(board.swim.error() == 0);
  board.write(kClear, kAction | kWriteMode);
  CHECK(board.disk->disk.has_writes());

  std::vector<std::byte> state;
  {
    auto archive = emu::StateArchive::writer(state);
    board.swim.sync_state(archive);
    board.drive.sync_state(archive);
  }
  const std::uint64_t then = board.now;
  CHECK(board.read_sector(5) == fresh);
  const std::uint64_t taken = board.now - then;
  {
    auto archive = emu::StateArchive::reader(state);
    board.swim.sync_state(archive);
    board.drive.sync_state(archive);
    archive.finish();
  }
  board.now = then;
  CHECK(board.read_sector(5) == fresh);
  CHECK(board.now - then == taken);

  auto expected = board.image;
  std::ranges::copy(fresh, expected.begin() + 4 * kSectorBytes);
  const WrittenMacDisk written = write_mac_disk(*board.disk);
  CHECK(written.extension == "dsk");
  CHECK(written.bytes == expected);
}

TEST_CASE("SWIM: reset leaves the ISM registers empty and inert", "[swim]") {
  Board board;
  board.switch_to_ism();

  // With no motor-selected drive and no FIFO entry, the handshake advertises neither marks nor bytes.
  CHECK(board.read(kHandshake) == 0x0c);
  CHECK(board.read(kSetup) == 0);
  CHECK(board.read(kPhases) == 0xf0);
  CHECK(board.read(kError) == 0);
  CHECK(board.read(kMark) == 0xff);
  CHECK(board.read(kError) == 0x04);
  CHECK(board.read(kData) == 0xff);
  CHECK(board.read(kError) == 0x04);

  board.swim.reset(board.now);
  CHECK_FALSE(board.swim.ism());
}

TEST_CASE("SWIM: parameter reads wrap through all sixteen places", "[swim]") {
  Board board;
  board.switch_to_ism();
  board.write(kClear, 0);

  for (int value = 0; value < 16; ++value) {
    board.write(kParameter, static_cast<std::uint8_t>(value));
  }
  board.write(kClear, 0);
  for (int value = 0; value < 16; ++value) {
    CHECK(board.read(kParameter) == static_cast<std::uint8_t>(value));
  }
  CHECK(board.read(kParameter) == 0);
}

TEST_CASE("SWIM: clearing the FIFO removes bytes and resets CRC state", "[swim]") {
  Board board;
  board.switch_to_ism();
  board.write(kSet, kWriteMode);
  board.write(kData, 0x11);
  board.write(kData, 0x22);
  CHECK((board.read(kHandshake) & 0xc0) == 0);

  board.write(kSet, kFifo);
  board.write(kClear, kFifo);
  CHECK((board.read(kHandshake) & 0xc0) == 0xc0);
  CHECK(board.read(kMark) == 0xff);
  CHECK(board.read(kError) == 0x04);
}

TEST_CASE("SWIM: a saved writing operation continues alike in a second controller", "[swim]") {
  Board first;
  Board second;
  first.switch_to_ism();
  second.switch_to_ism();
  first.write(kSet, kWriteMode);
  second.write(kSet, kWriteMode);
  first.write(kData, 0x12);
  first.write(kData, 0x34);
  second.write(kData, 0x12);
  second.write(kData, 0x34);
  first.write(kSet, kAction);
  second.write(kSet, kAction);

  std::vector<std::byte> state;
  {
    auto archive = emu::StateArchive::writer(state);
    first.swim.sync_state(archive);
  }
  {
    auto archive = emu::StateArchive::reader(state);
    second.swim.sync_state(archive);
  }

  first.now += kClock / 100;
  second.now += kClock / 100;
  first.swim.sync(first.now);
  second.swim.sync(second.now);
  CHECK(first.swim.error() == second.swim.error());
  CHECK(first.read(kHandshake) == second.read(kHandshake));
  CHECK(first.read(kError) == second.read(kError));
}

} // namespace vitrine::devices

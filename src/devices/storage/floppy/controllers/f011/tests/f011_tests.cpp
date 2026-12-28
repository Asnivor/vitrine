// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/f011/f011.h"
#include "devices/storage/floppy/formats/d81/d81.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <memory>
#include <vector>

namespace {

using namespace vitrine::devices;

enum Register { kControl, kCommand, kStatusA, kStatusB, kTrack, kSector, kSide, kData, kClock, kStep };
constexpr std::uint8_t kMotor = 0x20, kIrqEnable = 0x80;
constexpr std::uint8_t kBusy = 0x80, kDataRequest = 0x40, kNotFound = 0x10, kCrcError = 0x08, kTrack0 = 0x01,
                       kProtected = 0x02;
constexpr int kHz = 1'000'000;

struct Board {
  FloppyDrive drive{FloppyDriveProfile::kFloppy35};
  F011 fdc{drive};
  std::vector<std::uint8_t> image = std::vector<std::uint8_t>(819200);

  Board() {
    for (std::size_t i = 0; i < image.size(); ++i) {
      image[i] = static_cast<std::uint8_t>(i * 7 + i / 512);
    }
    fdc.configure_timing(kHz);
    insert();
    fdc.write(kControl, kMotor);
    run(1'500'000);  // up to speed
  }
  void insert() {
    drive.disk = std::make_shared<FluxDisk>(load_d81(image));
    fdc.disk_changed();
  }
  void run(int cycles) {
    for (int i = 0; i < cycles; ++i) {
      fdc.clock();
    }
  }
  // Runs until the command is over. Returns the cycles it took.
  int finish() {
    int cycles = 0;
    while ((fdc.peek(kStatusA) & kBusy) != 0 && cycles < 3 * kHz) {
      fdc.clock();
      ++cycles;
    }
    return cycles;
  }
  void find(int track, int sector, int side) {
    fdc.write(kTrack, static_cast<std::uint8_t>(track));
    fdc.write(kSector, static_cast<std::uint8_t>(sector));
    fdc.write(kSide, static_cast<std::uint8_t>(side));
    fdc.write(kControl, static_cast<std::uint8_t>(kMotor | (side == 0 ? 0x08 : 0)));
    finish();
  }
};

} // namespace

TEST_CASE("F011: a sector comes into the buffer", "[c65][f011]") {
  Board board;
  for (const int side : {0, 1}) {
    board.find(0, 3, side);
    board.fdc.write(kCommand, 0x01);  // the pointers to the start
    board.finish();
    board.fdc.write(kCommand, 0x40);
    CHECK(board.finish() < 200'000 + 20'000);
    CHECK((board.fdc.read(kStatusA) & (kNotFound | kCrcError | kDataRequest)) == kDataRequest);
    const std::size_t start = static_cast<std::size_t>(side) * 5120 + 1024;
    bool same = true;
    for (std::size_t i = 0; i < 512; ++i) {
      same = same && board.fdc.read(kData) == board.image[start + i];
    }
    CHECK(same);
  }
}

TEST_CASE("F011: a byte at a time, unbuffered", "[c65][f011]") {
  Board board;
  board.find(0, 1, 0);
  board.fdc.write(kCommand, 0x41);
  std::vector<std::uint8_t> bytes;
  for (int i = 0; i < 300'000 && (board.fdc.peek(kStatusA) & kBusy) != 0; ++i) {
    board.fdc.clock();
    if ((board.fdc.peek(kStatusA) & kDataRequest) != 0) {
      bytes.push_back(board.fdc.read(kData));
    }
  }
  REQUIRE(bytes.size() == 512);
  CHECK(std::vector<std::uint8_t>(board.image.begin(), board.image.begin() + 512) == bytes);
}

TEST_CASE("F011: a sector that isn't there", "[c65][f011]") {
  Board board;
  board.find(0, 11, 0);
  board.fdc.write(kControl, kMotor | kIrqEnable | 0x08);
  board.finish();
  board.fdc.write(kCommand, 0x40);
  CHECK_FALSE(board.fdc.irq());
  CHECK(board.finish() > 5 * 200'000);
  CHECK((board.fdc.read(kStatusA) & kNotFound) != 0);
  CHECK(board.fdc.irq());
}

TEST_CASE("F011: a sector written reads back, and only it has changed", "[c65][f011]") {
  Board board;
  board.find(0, 5, 1);
  board.fdc.write(kCommand, 0x01);
  board.finish();
  for (int i = 0; i < 512; ++i) {
    board.fdc.write(kData, static_cast<std::uint8_t>(255 - i));
  }
  board.fdc.write(kCommand, 0x80);
  board.finish();
  CHECK((board.fdc.read(kStatusA) & (kNotFound | kCrcError)) == 0);
  auto expected = board.image;
  for (std::size_t i = 0; i < 512; ++i) {
    expected[5120 + 4 * 512 + i] = static_cast<std::uint8_t>(255 - i);
  }
  CHECK(to_d81(*board.drive.disk) == expected);
}

TEST_CASE("F011: a protected disk isn't written", "[c65][f011]") {
  Board board;
  board.drive.disk->write_protected = true;
  board.find(0, 5, 1);
  CHECK((board.fdc.read(kStatusA) & kProtected) != 0);
  board.fdc.write(kCommand, 0x80);
  CHECK(board.finish() < 1000);
  CHECK(to_d81(*board.drive.disk) == board.image);
}

TEST_CASE("F011: the head steps, taking the step register's time", "[c65][f011]") {
  Board board;
  CHECK((board.fdc.read(kStatusA) & kTrack0) != 0);
  board.fdc.write(kStep, 96);  // 6 ms
  board.fdc.write(kCommand, 0x18);
  CHECK(board.finish() == 6000);
  CHECK(board.drive.current_cylinder() == 1);
  CHECK((board.fdc.read(kStatusA) & kTrack0) == 0);
  board.fdc.write(kCommand, 0x14);  // the time alone
  CHECK(board.finish() == 6000);
  CHECK(board.drive.current_cylinder() == 1);
  board.fdc.write(kCommand, 0x10);
  board.finish();
  CHECK(board.drive.current_cylinder() == 0);
}

TEST_CASE("F011: a track formatted by the program", "[c65][f011]") {
  Board board;
  board.find(0, 1, 0);
  // one sector, number 1, of 512 bytes, then gap to the index
  struct Byte {
    std::uint8_t data, clock;
  };
  std::vector<Byte> track;
  const auto add = [&](int count, int data, int clock = 0xFF) {
    track.insert(track.end(), static_cast<std::size_t>(count),
                 Byte{static_cast<std::uint8_t>(data), static_cast<std::uint8_t>(clock)});
  };
  add(12, 0x00);
  add(3, 0xA1, 0xFB);
  add(1, 0xFE);
  add(2, 0);  // track 0, side 0
  add(1, 1);
  add(1, 2);
  const auto header = mfm_format::id_field_crc(0, 0, 1, 2);
  add(1, header >> 8);
  add(1, header & 0xFF);
  add(22, 0x4E);
  add(12, 0x00);
  add(3, 0xA1, 0xFB);
  add(1, 0xFB);
  std::uint16_t crc = crc16::kInit;
  for (const int byte : {0xA1, 0xA1, 0xA1, 0xFB}) {
    crc = crc16::update(crc, static_cast<std::uint8_t>(byte));
  }
  for (int i = 0; i < 512; ++i) {
    add(1, 0x55);
    crc = crc16::update(crc, 0x55);
  }
  add(1, crc >> 8);
  add(1, crc & 0xFF);
  std::size_t next = 1;
  board.fdc.write(kCommand, 0x01);
  board.finish();
  board.fdc.write(kData, track[0].data);
  board.fdc.write(kClock, track[0].clock);
  board.fdc.write(kCommand, 0xA1);
  for (int i = 0; i < 500'000 && (board.fdc.peek(kStatusA) & kBusy) != 0; ++i) {
    board.fdc.clock();
    if ((board.fdc.peek(kStatusA) & kDataRequest) != 0) {
      const Byte byte = next < track.size() ? track[next] : Byte{0x4E, 0xFF};
      board.fdc.write(kClock, byte.clock);
      board.fdc.write(kData, byte.data);
      ++next;
    }
  }
  CHECK((board.fdc.peek(kStatusA) & kBusy) == 0);
  WeakBitRng rng;
  const auto written = board.drive.current_track(1);
  REQUIRE(written);
  const auto sectors = mfm_format::decode_sectors(*written, rng);
  REQUIRE(sectors.size() == 1);
  CHECK(sectors[0].id_crc_ok);
  CHECK(sectors[0].data_crc_ok);
  CHECK(sectors[0].r == 1);
  CHECK(sectors[0].data == std::vector<std::uint8_t>(512, 0x55));
}

TEST_CASE("F011: RES ends a command and leaves the motor on; the power stops it", "[c65][f011]") {
  Board board;
  board.find(0, 3, 0);
  board.fdc.write(kCommand, 0x40);
  CHECK((board.fdc.peek(kStatusA) & kBusy) != 0);
  board.fdc.reset();
  CHECK((board.fdc.peek(kStatusA) & kBusy) == 0);
  CHECK_FALSE(board.fdc.irq());
  CHECK(board.drive.motor_on);
  board.fdc.power_on();
  CHECK_FALSE(board.drive.motor_on);
  CHECK(board.fdc.peek(kControl) == 0);
  CHECK(board.fdc.peek(kTrack) == 0);
  CHECK(board.fdc.peek(kStep) == 0xFF);
}

TEST_CASE("F011: clearing the pointers takes a 60 microsecond round trip", "[c65][f011]") {
  Board board;

  board.fdc.write(kCommand, 0x01);
  // 0x80 busy, 0x20 equal, and 0x01 track zero make status A 0xA1 immediately.
  CHECK(board.fdc.peek(kStatusA) == 0xA1);
  CHECK(board.finish() == 60);
  // The round trip has ended, so busy is clear; equal and track zero remain.
  CHECK(board.fdc.peek(kStatusA) == 0x21);
  CHECK((board.fdc.peek(kStatusB) & 0x09) == 0x09);
}

TEST_CASE("F011: a disk change is reported and cleared by a remote drive selection", "[c65][f011]") {
  Board board;

  board.fdc.disk_changed();
  CHECK((board.fdc.peek(kStatusB) & 0x01) != 0);
  board.fdc.write(kControl, kMotor | 0x01);
  CHECK((board.fdc.peek(kStatusB) & 0x01) == 0);
}

TEST_CASE("F011: the 512-byte CPU buffer wraps and SWAP selects the second half", "[c65][f011]") {
  Board board;
  board.fdc.write(kCommand, 0x01);
  board.finish();

  for (int i = 0; i < 512; ++i) {
    // The first half is 0x11 and the second is 0x22.
    board.fdc.write(kData, i < 256 ? static_cast<std::uint8_t>(0x11) : static_cast<std::uint8_t>(0x22));
  }

  // After 512 writes the CPU pointer wraps to 0, so equal is set.
  CHECK((board.fdc.peek(kStatusA) & kDataRequest) == 0);
  CHECK((board.fdc.peek(kStatusA) & 0x20) != 0);
  CHECK(board.fdc.peek(kData) == 0x11);
  board.fdc.write(kControl, kMotor | 0x10);
  CHECK(board.fdc.peek(kData) == 0x22);
}

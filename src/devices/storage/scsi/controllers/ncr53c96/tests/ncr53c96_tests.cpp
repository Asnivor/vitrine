// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/ata/ata_device.h"
#include "devices/storage/scsi/bus_disk/scsi_bus_disk.h"
#include "devices/storage/scsi/controllers/ncr53c96/ncr53c96.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using namespace vitrine;
using devices::AtaImage;
using devices::Ncr53c96;
using devices::ScsiBusDisk;

namespace {

constexpr std::uint32_t kClock = 15'667'200;
constexpr int kId = 3;
constexpr std::uint32_t kSectors = 64;

enum Register : int {
  kCountLow = 0,
  kCountHigh = 1,
  kFifo = 2,
  kCommand = 3,
  kStatus = 4,
  kInterrupt = 5,
  kSequenceStep = 6,
  kFifoFlags = 7,
};
enum Command : int {
  kFlush = 0x01,
  kResetBus = 0x03,
  kTransfer = 0x10,
  kComplete = 0x11,
  kAccept = 0x12,
  kSelect = 0x41,
  kSelectWithMessage = 0x42,
  kByDma = 0x80,
};
enum Reason : int {
  kFunctionComplete = 0x08,
  kBusService = 0x10,
  kDisconnected = 0x20,
  kIllegal = 0x40,
  kBusReset = 0x80,
};
constexpr int kPhaseMask = 7;
constexpr int kDataOut = 0;
constexpr int kDataIn = 1;
constexpr int kStatusPhase = 3;

std::vector<std::uint8_t> contents() {
  std::vector<std::uint8_t> bytes(kSectors * AtaImage::kSectorSize);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    bytes[i] = static_cast<std::uint8_t>(i * 7 + i / 512);
  }
  return bytes;
}

struct Rig {
  std::vector<std::uint8_t> bytes = contents();
  AtaImage image = *AtaImage::open(bytes);
  ScsiBusDisk disk{kId, kClock};
  Ncr53c96 chip{kClock, 25'000'000};
  std::uint64_t clock = 0;

  Rig() {
    disk.attach(&image);
    chip.connect(kId, &disk);
    chip.reset(0);
    write(5, 0x99); // the selection's time limit
  }
  void write(int reg, int value) { chip.write(reg, static_cast<std::uint8_t>(value), clock); }
  int read(int reg) { return chip.read(reg, clock); }
  // What the chip interrupts for.
  int reason() {
    for (int i = 0; i < 2'000'000 && !chip.interrupt(); ++i) {
      clock += 8;
      chip.advance(clock);
    }
    REQUIRE(chip.interrupt());
    return read(kInterrupt);
  }
  int phase() { return read(kStatus) & kPhaseMask; }
  void select(std::initializer_list<int> command) {
    write(kCommand, kFlush);
    write(kStatus, kId);
    for (const int byte : command) {
      write(kFifo, byte);
    }
    write(kCommand, kSelect);
    CHECK(reason() == (kFunctionComplete | kBusService));
  }
  void count(int value) {
    write(kCountLow, value);
    write(kCountHigh, value >> 8);
  }
  bool wait_request() {
    for (int i = 0; i < 2'000'000 && !chip.data_request() && !chip.interrupt(); ++i) {
      clock += 8;
      chip.advance(clock);
    }
    return chip.data_request();
  }
  // The status and the message, and off the bus.
  int complete() {
    CHECK(phase() == kStatusPhase);
    write(kCommand, kComplete);
    CHECK(reason() == kFunctionComplete);
    CHECK((read(kFifoFlags) & 0x1f) == 2);
    const int status = read(kFifo);
    CHECK(read(kFifo) == 0); // COMMAND COMPLETE
    write(kCommand, kAccept);
    CHECK(reason() == kDisconnected);
    return status;
  }
};

} // namespace

TEST_CASE("NCR 53C96: a selection that nothing answers ends after the time asked for", "[scsi]") {
  Rig rig;
  rig.write(kStatus, 5);
  rig.write(kFifo, 0);
  rig.write(kCommand, kSelect);
  const std::uint64_t start = rig.clock;
  CHECK(rig.reason() == kDisconnected);
  // 8192 clocks of the chip's x the conversion factor x the register: 0.1 s
  const double seconds = static_cast<double>(rig.clock - start) / kClock;
  CHECK(seconds > 0.0999);
  CHECK(seconds < 0.1011);
}

TEST_CASE("NCR 53C96: sectors are read by DMA, a word at a time", "[scsi]") {
  Rig rig;
  rig.select({0x08, 0, 0, 9, 2, 0}); // READ(6), two sectors from the tenth
  std::vector<std::uint8_t> data;
  while (rig.phase() == kDataIn) {
    rig.count(512);
    rig.write(kCommand, kTransfer | kByDma);
    while (rig.wait_request()) {
      const std::uint16_t word = rig.chip.dma_read_word(rig.clock);
      data.push_back(static_cast<std::uint8_t>(word >> 8));
      data.push_back(static_cast<std::uint8_t>(word));
    }
    CHECK((rig.read(kStatus) & 0x10) != 0); // the counter has run out
    CHECK(rig.reason() == kBusService);
  }
  REQUIRE(data.size() == 1024);
  CHECK(std::equal(data.begin(), data.end(), rig.bytes.begin() + 9 * 512));
  CHECK(rig.complete() == 0);
}

TEST_CASE("NCR 53C96: sectors are written by DMA", "[scsi]") {
  Rig rig;
  rig.select({0x0a, 0, 0, 4, 1, 0}); // WRITE(6)
  REQUIRE(rig.phase() == kDataOut);
  rig.count(512);
  rig.write(kCommand, kTransfer | kByDma);
  int words = 0;
  while (rig.wait_request()) {
    rig.chip.dma_write_word(static_cast<std::uint16_t>(words * 0x0101), rig.clock);
    ++words;
  }
  CHECK(words == 256);
  CHECK(rig.reason() == kBusService);
  CHECK(rig.complete() == 0);
  rig.select({0x08, 0, 0, 4, 1, 0});
  rig.count(512);
  rig.write(kCommand, kTransfer | kByDma);
  for (int i = 0; i < 256; ++i) {
    REQUIRE(rig.wait_request());
    REQUIRE(rig.chip.dma_read_word(rig.clock) == static_cast<std::uint16_t>(i * 0x0101));
  }
  CHECK(rig.reason() == kBusService);
}

TEST_CASE("NCR 53C96: the target may want fewer bytes than the counter says", "[scsi]") {
  Rig rig;
  rig.select({0x12, 0, 0, 0, 36, 0}); // INQUIRY
  rig.count(64);
  rig.write(kCommand, kTransfer | kByDma);
  int bytes = 0;
  while (rig.wait_request()) {
    rig.chip.dma_read_word(rig.clock);
    bytes += 2;
  }
  CHECK(bytes == 36);
  CHECK(rig.reason() == kBusService);
  CHECK((rig.read(kStatus) & 0x10) == 0);
  CHECK(rig.read(kCountLow) == 64 - 36);
  CHECK(rig.complete() == 0);
}

TEST_CASE("NCR 53C96: a message goes before the command, and bytes may be taken one by one", "[scsi]") {
  Rig rig;
  rig.write(kStatus, kId);
  for (const int byte : {0x80, 0x03, 0, 0, 0, 18, 0}) { // IDENTIFY, then REQUEST SENSE
    rig.write(kFifo, byte);
  }
  rig.write(kCommand, kSelectWithMessage);
  CHECK(rig.reason() == (kFunctionComplete | kBusService));
  std::vector<int> data;
  while (rig.phase() == kDataIn) {
    rig.write(kCommand, kTransfer);
    CHECK(rig.reason() == kBusService);
    data.push_back(rig.read(kFifo));
  }
  REQUIRE(data.size() >= 3);
  CHECK((data[0] & 0x70) == 0x70);
  CHECK(rig.complete() == 0);
}

TEST_CASE("NCR 53C96: commands that don't fit the bus's state, and the bus's reset", "[scsi]") {
  Rig rig;
  rig.write(kCommand, kTransfer); // nothing is connected
  CHECK(rig.reason() == kIllegal);
  rig.select({0, 0, 0, 0, 0, 0});
  CHECK(rig.phase() == kStatusPhase);
  rig.write(kCommand, kResetBus);
  CHECK(rig.reason() == kBusReset);
  CHECK_FALSE(rig.disk.busy());
}

TEST_CASE("NCR 53C96: a sixteen byte FIFO ignores a seventeenth byte", "[scsi]") {
  Rig rig;
  for (int value = 0; value < 16; ++value) {
    rig.write(kFifo, value);
  }
  CHECK((rig.read(kFifoFlags) & 0x1F) == 16);

  rig.write(kFifo, 0xFE);
  CHECK((rig.read(kFifoFlags) & 0x1F) == 16); // the FIFO holds no more than 16 bytes
  for (int value = 0; value < 16; ++value) {
    CHECK(rig.chip.dma_read(rig.clock) == static_cast<std::uint8_t>(value));
  }
  CHECK(rig.chip.dma_read(rig.clock) == 0xFF); // an empty DMA read gives ones
  CHECK((rig.read(kFifoFlags) & 0x1F) == 0);
}

TEST_CASE("NCR 53C96: the transfer counter reaches zero on one byte", "[scsi]") {
  Rig rig;
  rig.select({0x12, 0, 0, 0, 36, 0}); // INQUIRY
  rig.count(1);
  rig.write(kCommand, kTransfer | kByDma);
  REQUIRE(rig.wait_request());

  rig.chip.dma_read_word(rig.clock);
  CHECK((rig.read(kStatus) & 0x10) != 0); // the byte count has reached 0
  CHECK(rig.read(kCountLow) == 0);
  CHECK(rig.read(kCountHigh) == 0);
  CHECK(rig.reason() == kBusService);
}

TEST_CASE("NCR 53C96: reset bus state is the same after a savestate restore", "[scsi]") {
  Rig first;
  first.write(8, 0x00); // config 1 uses bit 6 to suppress a reset interrupt
  first.write(kCommand, kResetBus);

  std::vector<std::byte> state;
  {
    auto writer = emu::StateArchive::writer(state);
    first.chip.sync_state(writer);
  }

  Rig second;
  second.clock = first.clock;
  second.write(8, 0x00);
  {
    auto reader = emu::StateArchive::reader(state);
    second.chip.sync_state(reader);
    reader.finish();
  }

  const int steps = 100'000;
  for (int step = 0; step < steps; ++step) {
    first.clock += 8;
    second.clock += 8;
    first.chip.advance(first.clock);
    second.chip.advance(second.clock);
  }

  CHECK(first.reason() == kBusReset);
  CHECK(second.reason() == kBusReset);
  CHECK(first.read(kInterrupt) == 0); // the previous read acknowledged both reset interrupts
  CHECK(second.read(kInterrupt) == 0);
}

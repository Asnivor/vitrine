// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/ata/ata_device.h"
#include "devices/storage/scsi/bus_disk/scsi_bus_disk.h"
#include "devices/storage/scsi/controllers/mesh/mesh.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using namespace vitrine;
using devices::AtaImage;
using devices::MeshScsi;
using devices::ScsiBusDisk;

namespace {

constexpr std::uint32_t kClock = 66'000'000;
constexpr int kId = 3;
constexpr std::uint32_t kSectors = 64;

enum Register : int {
  kCountLow = 0,
  kCountHigh = 1,
  kFifo = 2,
  kSequence = 3,
  kFifoCount = 6,
  kException = 7,
  kMask = 9,
  kInterrupt = 10,
  kDestination = 12,
  kTimeout = 15
};
enum Command : int {
  kArbitrate = 1,
  kSelect,
  kSendCommand,
  kGetStatus,
  kDataOut,
  kDataIn,
  kMessageOut,
  kMessageIn,
  kBusFree,
  kByDma = 0x80
};
constexpr int kDone = 1;
constexpr int kExcepted = 2;

struct Rig {
  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(kSectors * AtaImage::kSectorSize);
  AtaImage image;
  ScsiBusDisk disk{kId, kClock};
  MeshScsi chip{kClock, 0xE2};
  std::uint64_t clock = 0;

  Rig() : image(make_image()) {
    disk.attach(&image);
    chip.connect(kId, &disk);
    chip.reset(0);
    write(kMask, 7);
    write(kDestination, kId);
    write(kTimeout, 25);
  }
  AtaImage make_image() {
    for (std::size_t i = 0; i < bytes.size(); ++i) {
      bytes[i] = static_cast<std::uint8_t>(i * 7 + i / 512);
    }
    return *AtaImage::open(bytes);
  }
  void write(int reg, int value) { chip.write(reg, static_cast<std::uint8_t>(value), clock); }
  int read(int reg) { return chip.read(reg, clock); }
  template <class Done>
  void wait(const Done& done) {
    for (int i = 0; i < 4'000'000 && !done(); ++i) {
      clock += 8;
      chip.advance(clock);
    }
    REQUIRE(done());
  }
  // Runs one step of the bus; what the chip interrupts for.
  int step(int command, int count = 0) {
    write(kInterrupt, 7);
    write(kCountLow, count);
    write(kCountHigh, count >> 8);
    write(kSequence, command);
    return end();
  }
  int end() {
    wait([&] { return chip.interrupt(); });
    return read(kInterrupt);
  }
  void select(std::initializer_list<int> command) {
    REQUIRE(step(kArbitrate) == kDone);
    REQUIRE(step(kSelect) == kDone);
    write(kInterrupt, 7);
    write(kCountLow, static_cast<int>(command.size()));
    write(kCountHigh, 0);
    write(kSequence, kSendCommand);
    for (const int byte : command) {
      write(kFifo, byte);
    }
    REQUIRE(end() == kDone);
  }
  int finish() {
    REQUIRE(step(kGetStatus, 1) == kDone);
    const int status = read(kFifo);
    REQUIRE(step(kMessageIn, 1) == kDone);
    CHECK(read(kFifo) == 0); // COMMAND COMPLETE
    CHECK(step(kBusFree) == kDone);
    return status;
  }
};

} // namespace

TEST_CASE("MESH: a selection that nothing answers", "[scsi][mesh]") {
  Rig rig;
  rig.write(kDestination, 5);
  REQUIRE(rig.step(kArbitrate) == kDone);
  const std::uint64_t start = rig.clock;
  CHECK((rig.step(kSelect) & kExcepted) != 0);
  CHECK((rig.read(kException) & 1) != 0);
  CHECK(rig.clock - start > kClock / 5); // 25 x 10 ms
}

TEST_CASE("MESH: two sectors read by DMA and one written", "[scsi][mesh]") {
  Rig rig;
  rig.select({0x08, 0, 0, 9, 2, 0}); // READ(6), two sectors from the tenth
  rig.write(kInterrupt, 7);
  rig.write(kCountLow, 0);
  rig.write(kCountHigh, 1024 >> 8);
  rig.write(kSequence, kDataIn | kByDma);
  bool same = true;
  for (std::size_t i = 0; i < 1024; ++i) {
    rig.wait([&] { return rig.chip.data_request(); });
    same = same && rig.chip.dma_read(rig.clock) == rig.bytes[9 * 512 + i];
  }
  CHECK(same);
  CHECK(rig.end() == kDone);
  CHECK(rig.finish() == 0);

  rig.select({0x0A, 0, 0, 20, 1, 0}); // WRITE(6)
  rig.write(kInterrupt, 7);
  rig.write(kCountLow, 0);
  rig.write(kCountHigh, 512 >> 8);
  rig.write(kSequence, kDataOut | kByDma);
  for (int i = 0; i < 512; ++i) {
    rig.wait([&] { return rig.chip.data_request(); });
    rig.chip.dma_write(static_cast<std::uint8_t>(i * 3), rig.clock);
  }
  CHECK(rig.end() == kDone);
  CHECK(rig.finish() == 0);
  rig.select({0x08, 0, 0, 20, 1, 0});
  std::vector<int> first;
  rig.write(kInterrupt, 7);
  rig.write(kCountLow, 4);
  rig.write(kCountHigh, 0);
  rig.write(kSequence, kDataIn);
  rig.wait([&] { return rig.read(kFifoCount) == 4; });
  for (int i = 0; i < 4; ++i) {
    first.push_back(rig.read(kFifo));
  }
  CHECK(rig.end() == kDone); // only when the last byte is taken
  CHECK(first == std::vector<int>{0, 3, 6, 9});
}

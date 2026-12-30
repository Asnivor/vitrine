// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/bus_disk/scsi_bus_disk.h"
#include "devices/storage/scsi/ncr5380/ncr5380.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::uint32_t kClock = 7833600;
constexpr int kId = 0;

// The registers a program uses, and the bits.
constexpr int kData = 0;
constexpr int kInitiator = 1;
constexpr int kMode = 2;
constexpr int kTarget = 3;
constexpr int kStatus = 4;
constexpr int kBusAndStatus = 5;
constexpr int kStartSend = 5;
constexpr int kStartReceive = 7;

constexpr int kDataOutPhase = 0;
constexpr int kDataInPhase = 1;
constexpr int kCommandPhase = 2;
constexpr int kStatusPhase = 3;
constexpr int kMessageInPhase = 7;

struct Bench {
  Ncr5380 chip;
  ScsiBusDisk disk{kId, kClock};
  AtaImage image;
  std::uint64_t now = 0;

  explicit Bench(AtaImage contents) : image(std::move(contents)) {
    disk.attach(&image);
    chip.connect(kId, &disk);
  }

  int read(int reg) {
    now += 20;
    return chip.read(reg, now);
  }
  void write(int reg, int value) {
    now += 20;
    chip.write(reg, static_cast<std::uint8_t>(value), now);
  }
  bool wait(int reg, int mask, int value) {
    for (int i = 0; i < 100000; ++i) {
      if ((read(reg) & mask) == value) {
        return true;
      }
    }
    return false;
  }
  int phase() { return (read(kStatus) >> 2) & 7; }

  bool select(int id) {
    write(kTarget, 0);
    write(kData, 0x80);
    write(kMode, 1);  // arbitrate
    if ((read(kInitiator) & 0x40) == 0) {
      return false;
    }
    write(kInitiator, 0x04);
    write(kMode, 0);
    write(kData, 0x80 | (1 << id));
    write(kInitiator, 0x05);
    const bool answered = (read(kStatus) & 0x40) != 0;
    write(kInitiator, 0);
    return answered;
  }
  void send_by_hand(int phase_number, const std::vector<std::uint8_t>& bytes) {
    write(kTarget, phase_number);
    for (const std::uint8_t byte : bytes) {
      REQUIRE(wait(kStatus, 0x20, 0x20));
      REQUIRE(phase() == phase_number);
      write(kData, byte);
      write(kInitiator, 0x01);
      write(kInitiator, 0x11);
      REQUIRE(wait(kStatus, 0x20, 0));
      write(kInitiator, 0x01);
    }
    write(kInitiator, 0);
  }
  int receive_by_hand(int phase_number) {
    write(kTarget, phase_number);
    REQUIRE(wait(kStatus, 0x20, 0x20));
    REQUIRE(phase() == phase_number);
    const int value = read(kData);
    write(kInitiator, 0x10);
    REQUIRE(wait(kStatus, 0x20, 0));
    write(kInitiator, 0);
    return value;
  }
  // The status, once the message has gone and the bus is free.
  int complete() {
    const int status = receive_by_hand(kStatusPhase);
    CHECK(receive_by_hand(kMessageInPhase) == 0);
    CHECK((read(kStatus) & 0x40) == 0);
    return status;
  }
  std::vector<std::uint8_t> receive(std::size_t count) {
    std::vector<std::uint8_t> bytes;
    REQUIRE(wait(kStatus, 0x20, 0x20));
    write(kTarget, kDataInPhase);
    write(kMode, 2);
    write(kStartReceive, 0);
    for (std::size_t i = 0; i < count; ++i) {
      REQUIRE(wait(kBusAndStatus, 0x40, 0x40));
      now += 20;
      bytes.push_back(chip.dma_read(now));
    }
    write(kMode, 0);
    return bytes;
  }
  void send(const std::vector<std::uint8_t>& bytes) {
    REQUIRE(wait(kStatus, 0x20, 0x20));
    write(kTarget, kDataOutPhase);
    write(kInitiator, 0x01);
    write(kMode, 2);
    write(kStartSend, 0);
    for (const std::uint8_t byte : bytes) {
      REQUIRE(wait(kBusAndStatus, 0x40, 0x40));
      now += 20;
      chip.dma_write(byte, now);
    }
    REQUIRE(wait(kBusAndStatus, 0x40, 0x40));
    write(kMode, 0);
    write(kInitiator, 0);
  }
};

Bench make_bench() {
  std::vector<std::uint8_t> bytes(std::size_t{2048} * 512);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    bytes[i] = static_cast<std::uint8_t>(i / 512 + i % 251);
  }
  return Bench(*AtaImage::open(std::move(bytes)));
}

} // namespace

TEST_CASE("NCR 5380: a disk answers to its own ID and no other", "[scsi]") {
  Bench bench = make_bench();
  CHECK_FALSE(bench.select(3));
  bench.write(kInitiator, 0);
  CHECK(bench.select(kId));
}

TEST_CASE("NCR 5380: the disk's name and size", "[scsi]") {
  Bench bench = make_bench();
  REQUIRE(bench.select(kId));
  bench.send_by_hand(kCommandPhase, {0x12, 0, 0, 0, 36, 0});
  const auto name = bench.receive(36);
  CHECK(std::string(name.begin() + 8, name.begin() + 15) == "SEAGATE");
  CHECK(bench.complete() == 0);

  REQUIRE(bench.select(kId));
  bench.send_by_hand(kCommandPhase, {0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  CHECK(bench.receive(8) == std::vector<std::uint8_t>{0, 0, 0x07, 0xff, 0, 0, 2, 0});
  CHECK(bench.complete() == 0);
}

TEST_CASE("NCR 5380: the disk's own mode page names Apple, as Apple's disk setup requires", "[scsi]") {
  Bench bench = make_bench();
  REQUIRE(bench.select(kId));
  bench.send_by_hand(kCommandPhase, {0x1a, 0, 0x30, 0, 36, 0});
  constexpr std::size_t kHeader = 12;  // the header and its block descriptor
  const auto page = bench.receive(36);
  CHECK(page[0] == 35);
  CHECK(page[kHeader] == 0x30);
  CHECK(page[kHeader + 1] == 22);
  CHECK(std::string(page.begin() + kHeader + 2, page.end()) == "APPLE COMPUTER, INC   ");
  CHECK(bench.complete() == 0);
}

TEST_CASE("NCR 5380: sectors are written and read back", "[scsi]") {
  Bench bench = make_bench();
  REQUIRE(bench.select(kId));
  bench.send_by_hand(kCommandPhase, {0x08, 0, 0x01, 0x05, 2, 0});
  auto sectors = bench.receive(1024);
  CHECK(sectors[0] == static_cast<std::uint8_t>(0x105 + (0x105 * 512) % 251));
  CHECK(bench.complete() == 0);

  for (std::uint8_t& byte : sectors) {
    byte = static_cast<std::uint8_t>(~byte);
  }
  REQUIRE(bench.select(kId));
  bench.send_by_hand(kCommandPhase, {0x0a, 0, 0x01, 0x05, 2, 0});
  bench.send(sectors);
  CHECK(bench.complete() == 0);
  CHECK(bench.image.written_sectors() == 2);
  REQUIRE(bench.select(kId));
  bench.send_by_hand(kCommandPhase, {0x28, 0, 0, 0, 0x01, 0x05, 0, 0, 2, 0});
  CHECK(bench.receive(1024) == sectors);
  CHECK(bench.complete() == 0);
}

TEST_CASE("NCR 5380: the end of a transfer interrupts once its last byte has been taken", "[scsi]") {
  Bench bench = make_bench();
  REQUIRE(bench.select(kId));
  bench.send_by_hand(kCommandPhase, {0x12, 0, 0, 0, 5, 0});
  REQUIRE(bench.wait(kStatus, 0x20, 0x20));
  bench.write(kTarget, kDataInPhase);
  bench.write(kMode, 2);
  bench.write(kStartReceive, 0);
  for (int i = 0; i < 5; ++i) {
    REQUIRE(bench.wait(kBusAndStatus, 0x40, 0x40));
    CHECK(bench.phase() == kDataInPhase);
    CHECK_FALSE(bench.chip.interrupt());
    bench.now += 20;
    bench.chip.dma_read(bench.now);
  }
  REQUIRE(bench.wait(kBusAndStatus, 0x10, 0x10));
  CHECK(bench.phase() == kStatusPhase);
  bench.write(kMode, 0);
  CHECK(bench.complete() == 0);
}

TEST_CASE("NCR 5380: a sector past the end is refused, and the sense says why", "[scsi]") {
  Bench bench = make_bench();
  REQUIRE(bench.select(kId));
  bench.send_by_hand(kCommandPhase, {0x08, 0x1f, 0xff, 0xff, 1, 0});
  CHECK(bench.complete() == 2);
  REQUIRE(bench.select(kId));
  bench.send_by_hand(kCommandPhase, {0x03, 0, 0, 0, 18, 0});
  const auto sense = bench.receive(18);
  CHECK(sense[2] == 5);
  CHECK(sense[12] == 0x21);
  CHECK(bench.complete() == 0);
}

TEST_CASE("NCR 5380: a reset of the bus interrupts and frees it", "[scsi]") {
  Bench bench = make_bench();
  REQUIRE(bench.select(kId));
  CHECK((bench.read(kStatus) & 0x40) != 0);
  bench.write(kInitiator, 0x80);
  CHECK(bench.chip.interrupt());
  CHECK((bench.read(kStatus) & 0xc0) == 0x80);
  bench.write(kInitiator, 0);
  bench.read(7);
  CHECK_FALSE(bench.chip.interrupt());
}

} // namespace vitrine::devices

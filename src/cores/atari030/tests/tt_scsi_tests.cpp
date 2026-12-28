// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari030/clocks.h"
#include "cores/atari030/tt_scsi.h"

#include "devices/storage/scsi/bus_disk/scsi_bus_disk.h"
#include "devices/storage/ata/ata_device.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <utility>
#include <vector>

namespace vitrine::cores::atari030 {
namespace {
constexpr int kData = 0;
constexpr int kInitiator = 1;
constexpr int kMode = 2;
constexpr int kTarget = 3;
constexpr int kStatus = 4;
constexpr int kStartSend = 5;
constexpr int kStartReceive = 7;
constexpr int kRequest = 0x20;

// A driver's way with the port, as EmuTOS's: the command by hand and the data by DMA.
struct Bench {
  TtScsi port;
  devices::ScsiBusDisk disk{0, static_cast<std::uint32_t>(kMasterClock)};
  devices::AtaImage image;
  std::vector<std::uint8_t> st = std::vector<std::uint8_t>(64 * 1024);
  std::vector<std::uint8_t> tt = std::vector<std::uint8_t>(64 * 1024);
  std::int64_t now = 0;

  explicit Bench(devices::AtaImage contents) : image(std::move(contents)) {
    disk.attach(&image);
    port.connect(0, &disk);
    port.reset(0);
  }
  void pass(int ticks) {
    now += ticks;
    port.advance(now, {st, tt});
  }
  int read(int reg) {
    pass(32);
    return port.read_chip(reg, now);
  }
  void write(int reg, int value) {
    pass(32);
    port.write_chip(reg, static_cast<std::uint8_t>(value), now);
  }
  bool wait_request(bool on) {
    for (int i = 0; i < 200000; ++i) {
      if (((read(kStatus) & kRequest) != 0) == on) {
        return true;
      }
    }
    return false;
  }
  void command(const std::vector<std::uint8_t>& bytes) {
    write(kTarget, 0);
    write(kData, 0x80);
    write(kMode, 1);
    write(kInitiator, 0x04);
    write(kMode, 0);
    write(kData, 0x81);
    write(kInitiator, 0x05);
    REQUIRE((read(kStatus) & 0x40) != 0);
    write(kInitiator, 0);
    write(kTarget, 2);
    for (const auto byte : bytes) {
      REQUIRE(wait_request(true));
      write(kData, byte);
      write(kInitiator, 0x01);
      write(kInitiator, 0x11);
      REQUIRE(wait_request(false));
      write(kInitiator, 0x01);
    }
    write(kInitiator, 0);
  }
  void set_dma(std::uint32_t address, std::uint32_t count) {
    for (int i = 0; i < 4; ++i) {
      port.write_dma(1 + 2 * i, static_cast<std::uint8_t>(address >> (24 - 8 * i)));
      port.write_dma(9 + 2 * i, static_cast<std::uint8_t>(count >> (24 - 8 * i)));
    }
  }
  bool wait_interrupt() {
    for (int i = 0; i < 1000000 && !port.interrupt(); ++i) {
      pass(32);
    }
    return port.interrupt();
  }
};

Bench make_bench() {
  std::vector<std::uint8_t> bytes(256 * 512);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    bytes[i] = static_cast<std::uint8_t>(i * 7 + i / 512);
  }
  auto image = devices::AtaImage::open(std::move(bytes));
  REQUIRE(image.has_value());
  return Bench(std::move(*image));
}
std::uint8_t expected(std::size_t offset) { return static_cast<std::uint8_t>(offset * 7 + offset / 512); }
} // namespace

TEST_CASE("TT SCSI: a sector goes to the TT RAM by DMA, and the chip interrupts at its end", "[atari030][scsi]") {
  auto bench = make_bench();
  bench.command({0x08, 0, 0, 3, 1, 0});
  REQUIRE(bench.wait_request(true));
  bench.set_dma(0x01000100, 512);
  bench.write(kTarget, 1);
  bench.port.write_dma(0x15, 0);
  bench.port.write_dma(0x15, 2);
  bench.write(kMode, 2);
  const auto start = bench.now;
  bench.write(kStartReceive, 0);
  REQUIRE(bench.wait_interrupt());
  CHECK(bench.now - start >= 512 * TtScsi::kByteTime - TtScsi::kByteTime);
  for (std::size_t i = 0; i < 512; ++i) {
    REQUIRE(bench.tt[0x100 + i] == expected(3 * 512 + i));
  }
  CHECK(bench.tt[0x300] == 0);
  CHECK(bench.port.read_dma(5) == 0x03);
  CHECK(bench.port.read_dma(7) == 0x00);
  CHECK(bench.port.dma_interrupt()); // the count has run out
}

TEST_CASE("TT SCSI: what doesn't fill a longword stays in the residue register", "[atari030][scsi]") {
  auto bench = make_bench();
  bench.command({0x12, 0, 0, 0, 6, 0}); // INQUIRY, six bytes
  REQUIRE(bench.wait_request(true));
  bench.st[0x204] = 0x55;
  bench.set_dma(0x200, 512);
  bench.write(kTarget, 1);
  bench.port.write_dma(0x15, 2);
  bench.write(kMode, 2);
  bench.write(kStartReceive, 0);
  REQUIRE(bench.wait_interrupt());
  CHECK(bench.port.read_dma(7) == 0x06);
  CHECK(bench.st[0x204] == 0x55);
  CHECK_FALSE(bench.port.dma_interrupt());
}

TEST_CASE("TT SCSI: a sector is written from memory, and no memory is a bus error", "[atari030][scsi]") {
  auto bench = make_bench();
  for (std::size_t i = 0; i < 512; ++i) {
    bench.st[0x400 + i] = static_cast<std::uint8_t>(255 - i);
  }
  bench.command({0x0a, 0, 0, 9, 1, 0});
  REQUIRE(bench.wait_request(true));
  bench.set_dma(0x400, 512);
  bench.write(kTarget, 0);
  bench.write(kMode, 2);
  bench.write(kInitiator, 0x01);
  bench.write(kStartSend, 0);
  bench.port.write_dma(0x15, 1);
  bench.port.write_dma(0x15, 3);
  REQUIRE(bench.wait_interrupt());
  std::array<std::uint8_t, 512> sector{};
  REQUIRE(bench.image.read(9, sector));
  CHECK(sector[0] == 255);
  CHECK(sector[511] == 0);

  auto other = make_bench();
  other.command({0x08, 0, 0, 0, 1, 0});
  REQUIRE(other.wait_request(true));
  other.set_dma(0x00800000, 512);
  other.write(kTarget, 1);
  other.port.write_dma(0x15, 2);
  other.write(kMode, 2);
  other.write(kStartReceive, 0);
  for (int i = 0; i < 1000; ++i) {
    other.pass(32);
  }
  CHECK((other.port.read_dma(0x15) & 0x80) != 0);
  CHECK(other.port.dma_interrupt());
}

} // namespace vitrine::cores::atari030

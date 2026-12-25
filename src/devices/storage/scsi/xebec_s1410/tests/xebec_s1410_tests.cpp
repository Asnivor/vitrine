// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/xebec_s1410/xebec_s1410.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <vector>

using vitrine::devices::DiskImage;
using vitrine::devices::XebecS1410;

namespace {

constexpr std::int64_t kSecond = 4'000'000;
constexpr std::size_t kSector = 256;

struct Bus {
  std::shared_ptr<DiskImage> disk;
  XebecS1410 board;
  std::int64_t time = 0;

  explicit Bus(bool with_disk = true, XebecS1410::Sectors sectors = XebecS1410::Sectors::k256)
      : board(kSecond, sectors) {
    if (with_disk) {
      std::vector<std::uint8_t> bytes(std::size_t{306} * 4 * 32 * kSector);
      for (std::size_t n = 0; n < bytes.size(); ++n) {
        bytes[n] = static_cast<std::uint8_t>(n / kSector);
      }
      disk = DiskImage::open(std::move(bytes));
    }
    board.attach(disk.get());
    board.reset();
  }
  void wait() {
    if (!board.request()) {
      REQUIRE(board.next_event() != INT64_MAX);
      time = board.next_event();
      board.run_to(time);
    }
  }
  std::uint8_t take() {
    wait();
    REQUIRE(board.input());
    const auto value = board.data();
    board.acknowledge(0, time);
    return value;
  }
  void give(std::uint8_t value) {
    wait();
    REQUIRE_FALSE(board.input());
    board.acknowledge(value, time);
  }
  void command(const std::array<std::uint8_t, 6>& bytes) {
    board.select(time);
    for (const auto byte : bytes) {
      REQUIRE(board.busy());
      give(byte);
    }
  }
  // The status byte, and the end of the command.
  std::uint8_t status() {
    wait();
    REQUIRE(board.command());
    const auto value = take();
    wait();
    REQUIRE(board.message());
    CHECK(take() == 0);
    CHECK_FALSE(board.busy());
    return value;
  }
};

} // namespace

TEST_CASE("Xebec S1410: reads sectors one after another", "[xebec_s1410]") {
  Bus bus;
  bus.command({0x08, 0, 0, 5, 2, 0});
  for (int n = 0; n < 512; ++n) {
    REQUIRE(bus.take() == (n < 256 ? 5 : 6));
  }
  CHECK(bus.status() == 0);
}

TEST_CASE("Xebec S1410: a written sector is kept and its neighbour is whole", "[xebec_s1410]") {
  Bus bus;
  bus.command({0x0A, 0, 1, 1, 1, 0});
  for (int n = 0; n < 256; ++n) {
    bus.give(static_cast<std::uint8_t>(255 - n));
  }
  CHECK(bus.status() == 0);
  const auto contents = bus.disk->contents();
  CHECK(contents[0x10100] == 255);
  CHECK(contents[0x101FF] == 0);
  CHECK(contents[0x10000] == 0x00);
  CHECK(contents[0x10200] == 0x02);
}

TEST_CASE("Xebec S1410: the jumper for sectors of 512 bytes", "[xebec_s1410]") {
  Bus bus(true, XebecS1410::Sectors::k512);
  bus.command({0x08, 0, 0, 5, 2, 0});
  for (int n = 0; n < 1024; ++n) {
    REQUIRE(bus.take() == n / 256 + 10); // the image counts in halves
  }
  CHECK(bus.status() == 0);
}

TEST_CASE("Xebec S1410: errors are told by the status and the sense bytes", "[xebec_s1410]") {
  Bus bus;
  bus.command({0x08, 0x1F, 0xFF, 0xFF, 1, 0}); // past the end
  CHECK(bus.status() == 0x02);
  bus.command({0x03, 0, 0, 0, 0, 0});
  CHECK(bus.take() == 0xA1);
  CHECK(bus.take() == 0x1F);
  CHECK(bus.take() == 0xFF);
  CHECK(bus.take() == 0xFF);
  CHECK(bus.status() == 0);

  bus.command({0x00, 0x20, 0, 0, 0, 0}); // the second drive, which isn't there
  CHECK((bus.status() & 0x02) != 0);

  Bus empty(false);
  empty.command({0x00, 0, 0, 0, 0, 0});
  CHECK(empty.status() == 0x02);
}

TEST_CASE("Xebec S1410: a far seek takes longer than a near one", "[xebec_s1410]") {
  Bus bus;
  const auto seek = [&](std::uint8_t high, std::uint8_t low) {
    const auto start = bus.time;
    bus.command({0x0B, 0, high, low, 0, 0});
    CHECK(bus.status() == 0);
    return bus.time - start;
  };
  const auto near = seek(0, 128); // one cylinder
  const auto far = seek(0x80, 0); // two hundred and fifty five
  CHECK(far - near > kSecond / 2);
  CHECK(far - near < kSecond);
}

TEST_CASE("Xebec S1410: a formatted track holds 6C", "[xebec_s1410]") {
  Bus bus;
  bus.command({0x06, 0, 0, 40, 1, 0});
  CHECK(bus.status() == 0);
  const auto contents = bus.disk->contents();
  CHECK(contents[31 * 256] == 31);
  CHECK(contents[32 * 256] == 0x6C);
  CHECK(contents[63 * 256 + 255] == 0x6C);
  CHECK(contents[64 * 256] == 64);
}

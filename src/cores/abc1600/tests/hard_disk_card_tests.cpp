// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The ABC 1600's hard disk card on its own: commands through its registers, blocks by the DMA's cycles, and when it
// asks for an interrupt.

#include "cores/abc1600/hard_disk_card.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace {

using vitrine::cores::abc1600::HardDiskCard;
using vitrine::devices::DiskImage;

constexpr std::int64_t kSecond = 8'000'000;
constexpr std::size_t kSector = 512;

// The status register.
constexpr std::uint8_t kRequest = 0x01;
constexpr std::uint8_t kDataNotCommand = 0x02;
constexpr std::uint8_t kBusy = 0x04;
constexpr std::uint8_t kFromComputer = 0x08;
// The mode register.
constexpr std::uint8_t kDma = 0x40;
constexpr std::uint8_t kInterrupts = 0x80;

struct Card {
  std::shared_ptr<DiskImage> disk;
  HardDiskCard card{kSecond};

  Card() {
    std::vector<std::uint8_t> bytes(std::size_t{306} * 4 * 17 * kSector);
    for (std::size_t at = 0; at < bytes.size(); ++at) {
      bytes[at] = static_cast<std::uint8_t>(at / kSector + at);
    }
    disk = DiskImage::open(std::move(bytes));
    card.attach(disk.get());
    card.reset();
  }
  void wait() {
    if ((card.status() & kRequest) == 0) {
      REQUIRE(card.next_event() != INT64_MAX);
      card.run_to(card.next_event());
    }
    REQUIRE((card.status() & kRequest) != 0);
  }
  void command(const std::array<std::uint8_t, 6>& bytes) {
    CHECK((card.status() & kBusy) == 0);
    card.select();
    CHECK((card.status() & kBusy) != 0);
    for (const auto byte : bytes) {
      wait();
      CHECK((card.status() & (kDataNotCommand | kFromComputer)) == kFromComputer);
      card.write_data(byte);
    }
  }
  // The status byte. The message after it is acknowledged by the card, and the bus is free.
  std::uint8_t finish() {
    wait();
    CHECK((card.status() & (kDataNotCommand | kFromComputer)) == 0);
    const auto value = card.read_data();
    while (card.next_event() != INT64_MAX) {
      card.run_to(card.next_event());
    }
    CHECK((card.status() & kBusy) == 0);
    return value;
  }
};

} // namespace

TEST_CASE("ABC 1600 hard disk card: its switches are read while the bus is free", "[abc1600]") {
  Card fixture;
  CHECK((fixture.card.status() & (kRequest | kBusy)) == 0);
  CHECK(fixture.card.read_data() == 0x37);
  CHECK_FALSE(fixture.card.interrupt());
}

TEST_CASE("ABC 1600 hard disk card: a DMA reads a block and the end of the command interrupts", "[abc1600]") {
  Card fixture;
  auto& card = fixture.card;
  card.write_mode(kDma | kInterrupts);
  fixture.command({0x08, 0, 0, 3, 1, 0}); // read block 3
  for (std::size_t at = 0; at < kSector; ++at) {
    fixture.wait();
    REQUIRE(card.dma_request());
    REQUIRE_FALSE(card.interrupt()); // the data are the DMA's
    REQUIRE(card.dma_read() == static_cast<std::uint8_t>(3 + at));
  }
  fixture.wait();
  CHECK_FALSE(card.dma_request());
  CHECK(card.interrupt());
  CHECK(fixture.finish() == 0);
  CHECK_FALSE(card.interrupt());
}

TEST_CASE("ABC 1600 hard disk card: a DMA writes a block, and the processor reads it back", "[abc1600]") {
  Card fixture;
  auto& card = fixture.card;
  card.write_mode(kDma);
  fixture.command({0x0A, 0, 0, 7, 1, 0}); // write block 7
  for (std::size_t at = 0; at < kSector; ++at) {
    fixture.wait();
    REQUIRE(card.dma_request());
    card.dma_write(static_cast<std::uint8_t>(at * 3));
  }
  CHECK(fixture.finish() == 0);
  DiskImage::Sector sector{};
  REQUIRE(fixture.disk->read(7, sector));
  CHECK(sector[100] == static_cast<std::uint8_t>(300));

  card.write_mode(0);
  fixture.command({0x08, 0, 0, 7, 1, 0});
  for (std::size_t at = 0; at < kSector; ++at) {
    fixture.wait();
    REQUIRE_FALSE(card.dma_request());
    REQUIRE(card.read_data() == static_cast<std::uint8_t>(at * 3));
  }
  CHECK(fixture.finish() == 0);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/upd71071/upd71071.h"

#include <catch2/catch_test_macros.hpp>
#include <vector>

using vitrine::devices::Upd71071;

namespace {

void program(Upd71071& dma, int channel, std::uint32_t address, int count, int mode) {
  dma.write(1, static_cast<std::uint8_t>(channel));
  dma.write(2, static_cast<std::uint8_t>(count));
  dma.write(3, static_cast<std::uint8_t>(count >> 8));
  for (int byte = 0; byte < 4; ++byte) {
    dma.write(4 + byte, static_cast<std::uint8_t>(address >> (byte * 8)));
  }
  dma.write(10, static_cast<std::uint8_t>(mode));
  dma.write(15, static_cast<std::uint8_t>(0x0F & ~(1 << channel)));
}

} // namespace

TEST_CASE("uPD71071 moves count + 1 bytes, says so once and masks the channel", "[fmtowns][upd71071]") {
  Upd71071 dma;
  dma.reset();
  CHECK_FALSE(dma.take(3).has_value());
  program(dma, 3, 0x81234560, 1, 0x44);
  const auto first = dma.take(3);
  REQUIRE(first.has_value());
  CHECK(first->address == 0x81234560);
  CHECK(first->bytes == 1);
  CHECK(first->direction == Upd71071::Direction::ToMemory);
  CHECK_FALSE(first->last);
  CHECK(dma.read(11) == 0);
  const auto second = dma.take(3);
  REQUIRE(second.has_value());
  CHECK(second->address == 0x81234561);
  CHECK(second->last);
  CHECK(dma.read(11) == 0x08);
  CHECK(dma.read(11) == 0);
  CHECK_FALSE(dma.take(3).has_value());
  CHECK(dma.read(15) == 0x0F);
}

TEST_CASE("uPD71071 moves words, and starts again from its base registers", "[fmtowns][upd71071]") {
  Upd71071 dma;
  dma.reset();
  program(dma, 1, 0x1000, 1, 0x59); // from memory, words, auto-initialise
  // The next block's base, set while the first one runs.
  dma.write(1, 1 | 4);
  dma.write(5, 0x20);
  dma.write(2, 0);
  dma.write(1, 1);
  CHECK(dma.read(5) == 0x10);
  CHECK(dma.take(1)->address == 0x1000);
  const auto last = dma.take(1);
  CHECK(last->address == 0x1002);
  CHECK(last->bytes == 2);
  CHECK(last->direction == Upd71071::Direction::FromMemory);
  CHECK(last->last);

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  dma.sync_state(writer);
  Upd71071 copy;
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  copy.sync_state(reader);
  const auto again = copy.take(1);
  REQUIRE(again.has_value());
  CHECK(again->address == 0x2000);
  CHECK(again->last);
}

TEST_CASE("uPD71071 reset returns every channel to the masked idle state", "[fmtowns][upd71071]") {
  Upd71071 dma;
  dma.write(1, 2);
  dma.write(15, 0);
  dma.write(8, 0x21);
  dma.reset();

  CHECK(dma.read(1) == 0x01);
  CHECK(dma.read(15) == 0x0F);
  CHECK(dma.read(8) == 0x00);
  CHECK(dma.read(9) == 0x00);
  CHECK(dma.read(11) == 0x00);
  CHECK(dma.read(14) == 0x00);
  CHECK(dma.address(0) == 0);
  CHECK(dma.count(0) == 0);
  CHECK_FALSE(dma.take(0).has_value());
}

TEST_CASE("uPD71071 initialise writes the reset command and preserve the bus width", "[fmtowns][upd71071]") {
  Upd71071 dma;
  dma.reset();
  dma.write(15, 0);
  dma.write(0, 0x03);

  // 0x02 selects the 16-bit bus; the RES bit 0 resets and is not retained.
  CHECK(dma.read(0) == 0x02);
  CHECK(dma.read(15) == 0x0F);
  CHECK_FALSE(dma.take(0).has_value());
}

TEST_CASE("uPD71071 channel selection exposes base registers only while base mode is set", "[fmtowns][upd71071]") {
  Upd71071 dma;
  dma.reset();
  dma.write(1, 3);
  dma.write(4, 0x78);
  dma.write(5, 0x56);
  dma.write(6, 0x34);
  dma.write(7, 0x12);
  dma.write(2, 0xFE);
  dma.write(3, 0xCA);

  CHECK(dma.read(1) == 0x08); // channel 3's 1 << 3 bit
  CHECK(dma.read(4) == 0x78);
  CHECK(dma.read(7) == 0x12);
  CHECK(dma.read(2) == 0xFE);
  CHECK(dma.read(3) == 0xCA);

  dma.write(1, 3 | 4);
  CHECK(dma.read(1) == 0x18);
  dma.write(5, 0x99);
  CHECK(dma.read(5) == 0x99);
  CHECK(dma.address(3) == 0x12345678);
  CHECK(dma.count(3) == 0xCAFE);
}

TEST_CASE("uPD71071 an address byte merge leaves the other three bytes unchanged", "[fmtowns][upd71071]") {
  Upd71071 dma;
  dma.reset();
  dma.write(1, 2);
  for (int byte = 0; byte < 4; ++byte) {
    dma.write(4 + byte, static_cast<std::uint8_t>(0xA1 + byte));
  }

  dma.write(6, 0x5C);
  CHECK(dma.read(4) == 0xA1);
  CHECK(dma.read(5) == 0xA2);
  CHECK(dma.read(6) == 0x5C);
  CHECK(dma.read(7) == 0xA4);
  CHECK(dma.address(2) == 0xA45CA2A1);
}

TEST_CASE("uPD71071 count registers merge low and high bytes independently", "[fmtowns][upd71071]") {
  Upd71071 dma;
  dma.reset();
  dma.write(1, 1);
  dma.write(2, 0x34);
  dma.write(3, 0xAB);

  CHECK(dma.read(2) == 0x34);
  CHECK(dma.read(3) == 0xAB);
  CHECK(dma.count(1) == 0xAB34);
  dma.write(2, 0xCD);
  CHECK(dma.read(2) == 0xCD);
  CHECK(dma.read(3) == 0xAB);
  CHECK(dma.count(1) == 0xABCD);
}

TEST_CASE("uPD71071 mode selects word transfers and address direction", "[fmtowns][upd71071]") {
  Upd71071 dma;
  dma.reset();
  program(dma, 0, 0x1004, 2, 0xE9); // words, from memory, decrement

  const auto first = dma.take(0);
  REQUIRE(first.has_value());
  CHECK(first->address == 0x1004);
  CHECK(first->bytes == 2);
  CHECK(first->direction == Upd71071::Direction::FromMemory);
  CHECK_FALSE(first->last);
  CHECK(dma.address(0) == 0x1002);

  const auto second = dma.take(0);
  REQUIRE(second.has_value());
  CHECK(second->address == 0x1002);
  CHECK(dma.address(0) == 0x1000);
  CHECK_FALSE(second->last);

  const auto last = dma.take(0);
  REQUIRE(last.has_value());
  CHECK(last->address == 0x1000);
  CHECK(last->bytes == 2);
  CHECK(last->last);
}

TEST_CASE("uPD71071 a zero count still performs one transfer and wraps its remaining count", "[fmtowns][upd71071]") {
  Upd71071 dma;
  dma.reset();
  program(dma, 2, 0x4000, 0, 0x40);

  const auto transfer = dma.take(2);
  REQUIRE(transfer.has_value());
  CHECK(transfer->address == 0x4000);
  CHECK(transfer->last);
  CHECK(dma.address(2) == 0x4001);
  CHECK(dma.count(2) == 0xFFFF);
  CHECK(dma.read(11) == 0x04);
  CHECK(dma.read(15) == 0x0F);
}

TEST_CASE("uPD71071 halfway savestate continues the same address and count", "[fmtowns][upd71071]") {
  Upd71071 dma;
  dma.reset();
  program(dma, 1, 0x12345678, 5, 0x40);
  const auto original = dma.take(1);
  REQUIRE(original.has_value());
  CHECK(original->address == 0x12345678);

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  dma.sync_state(writer);
  Upd71071 copy;
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  copy.sync_state(reader);

  for (int remaining = 0; remaining < 5; ++remaining) {
    const auto from_original = dma.take(1);
    const auto from_copy = copy.take(1);
    REQUIRE(from_original.has_value());
    REQUIRE(from_copy.has_value());
    CHECK(from_copy->address == from_original->address);
    CHECK(from_copy->bytes == from_original->bytes);
    CHECK(from_copy->direction == from_original->direction);
    CHECK(from_copy->last == from_original->last);
  }
  CHECK(dma.address(1) == 0x1234567E);
  CHECK(copy.address(1) == 0x1234567E);
  CHECK(dma.count(1) == 0xFFFF);
  CHECK(copy.count(1) == 0xFFFF);
}

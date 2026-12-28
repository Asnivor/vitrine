// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/tms9911/tms9911.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using vitrine::devices::Tms9911;

namespace {

void load(Tms9911& chip, std::uint16_t value) {
  for (int bit = 0; bit < 16; ++bit) {
    chip.write(bit, (value >> bit & 1) != 0);
  }
}

} // namespace

TEST_CASE("TMS9911: a channel counts up to its last address", "[tms9911]") {
  Tms9911 chip;
  chip.write(31, true);
  chip.write(25, true); // channel 1
  chip.write(19, false);
  load(chip, 0x1003);
  chip.write(16, true);
  load(chip, 0x1000);
  CHECK_FALSE(chip.request(1).has_value());
  chip.write(17, true);
  CHECK_FALSE(chip.request(0).has_value());
  for (std::uint16_t address = 0x1000; address < 0x1003; ++address) {
    const auto transfer = chip.request(1);
    REQUIRE(transfer.has_value());
    CHECK(transfer->address == address);
    CHECK_FALSE(transfer->from_memory);
  }
  CHECK_FALSE(chip.request(1).has_value());
  CHECK(chip.read(21));
  CHECK_FALSE(chip.interrupt());
  chip.write(22, true);
  CHECK(chip.interrupt());
  chip.write(21, false);
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("TMS9911: reset restores both channels and control state", "[tms9911]") {
  Tms9911 chip;
  chip.write(25, true);
  chip.write(17, true);
  chip.write(19, true);
  chip.write(22, true);
  chip.write(30, true);

  CHECK(chip.read(17));
  CHECK(chip.read(19));
  CHECK(chip.read(22));
  CHECK(chip.read(25));
  CHECK(chip.read(30));

  chip.reset();
  CHECK_FALSE(chip.read(17));
  CHECK_FALSE(chip.read(19));
  CHECK_FALSE(chip.read(22));
  CHECK_FALSE(chip.read(25));
  CHECK_FALSE(chip.read(30));
  CHECK_FALSE(chip.read(23));
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("TMS9911: address and last address are separate 16-bit registers", "[tms9911]") {
  Tms9911 chip;
  chip.write(31, true);
  chip.write(25, true);

  load(chip, 0xABCD); // at_address is false after reset, so this is the last address
  CHECK(chip.read(16) == false);
  CHECK(chip.read(0));
  CHECK(chip.read(15));

  chip.write(16, true);
  load(chip, 0x4001);
  CHECK(chip.read(16));
  CHECK(chip.read(0));
  CHECK(chip.read(14));
  CHECK_FALSE(chip.read(15));
  CHECK(chip.read(31)); // the presence bit
}

TEST_CASE("TMS9911: word mode advances by two and stops at the last address", "[tms9911]") {
  Tms9911 chip;
  chip.write(31, true);
  chip.write(25, true);
  chip.write(20, true);
  chip.write(19, true);

  load(chip, 0x2004); // last address
  chip.write(16, true);
  load(chip, 0x2000); // start address
  chip.write(17, true);

  const auto first = chip.request(1);
  REQUIRE(first.has_value());
  CHECK(first->address == 0x2000);
  CHECK(first->from_memory);

  const auto second = chip.request(1);
  REQUIRE(second.has_value());
  CHECK(second->address == 0x2002);
  CHECK(chip.read(21));       // 0x2004 is reached by the second increment
  CHECK_FALSE(chip.read(17)); // the channel is disabled at the end of the range
  CHECK_FALSE(chip.request(1).has_value());
}

TEST_CASE("TMS9911: carry on continues beyond the last address", "[tms9911]") {
  Tms9911 chip;
  chip.write(31, true);
  chip.write(25, true);
  chip.write(18, true);
  load(chip, 0x1001);
  chip.write(16, true);
  load(chip, 0x1000);
  chip.write(17, true);

  const auto first = chip.request(1);
  REQUIRE(first.has_value());
  CHECK(first->address == 0x1000);
  CHECK(chip.read(21)); // the first transfer reaches the last address
  CHECK(chip.read(17)); // carry-on keeps the channel enabled

  const auto second = chip.request(1);
  REQUIRE(second.has_value());
  CHECK(second->address == 0x1001);
  CHECK(chip.read(17));
}

TEST_CASE("TMS9911: channel selection has a previous-channel return bit", "[tms9911]") {
  Tms9911 chip;
  chip.write(31, true);
  CHECK_FALSE(chip.read(25));

  chip.write(25, true);
  CHECK(chip.read(25));
  chip.write(24, true);
  CHECK_FALSE(chip.read(25));

  chip.write(25, true);
  chip.write(25, false);
  CHECK_FALSE(chip.read(25)); // channel 1 is now the previous channel
  chip.write(24, true);
  CHECK(chip.read(25)); // bit 24 restores the previous channel, which was channel 1
}

TEST_CASE("TMS9911: chained requests move from channel zero to channel one", "[tms9911]") {
  Tms9911 chip;
  chip.write(31, true);
  chip.write(30, true);

  chip.write(25, true);
  load(chip, 0x7001);
  chip.write(16, true);
  load(chip, 0x7000);
  chip.write(17, true);

  const auto channel_one = chip.request(0);
  REQUIRE(channel_one.has_value());
  CHECK(channel_one->address == 0x7000);
  CHECK_FALSE(chip.request(1).has_value()); // chain mode only redirects when channel 0 is disabled
}

TEST_CASE("TMS9911: state restores a channel in the middle of a transfer", "[tms9911]") {
  Tms9911 first;
  first.write(31, true);
  first.write(25, true);
  load(first, 0x4003);
  first.write(16, true);
  load(first, 0x4000);
  first.write(17, true);

  const auto before_save = first.request(1);
  REQUIRE(before_save.has_value());
  CHECK(before_save->address == 0x4000);

  std::vector<std::byte> bytes;
  {
    auto writer = vitrine::emu::StateArchive::writer(bytes);
    first.sync_state(writer);
  }

  Tms9911 second;
  {
    auto reader = vitrine::emu::StateArchive::reader(bytes);
    second.sync_state(reader);
  }

  for (Tms9911* chip : {&first, &second}) {
    const auto next = chip->request(1);
    REQUIRE(next.has_value());
    CHECK(next->address == 0x4001);
    const auto final = chip->request(1);
    REQUIRE(final.has_value());
    CHECK(final->address == 0x4002);
  }
}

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

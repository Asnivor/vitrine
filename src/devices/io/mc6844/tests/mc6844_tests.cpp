// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc6844/mc6844.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Mc6844;

namespace {

// Channel 1, as the FM-11's boot ROM sets it up for a sector (at 554C).
void prepare(Mc6844& dma, int count) {
  dma.write(0x04, 0x04);
  dma.write(0x05, 0x00);
  dma.write(0x06, static_cast<std::uint8_t>(count >> 8));
  dma.write(0x07, static_cast<std::uint8_t>(count & 0xFF));
  dma.write(0x11, 0x04);
  dma.write(0x14, 0x03);
}

} // namespace

TEST_CASE("MC6844: a channel counts its bytes and ends", "[mc6844]") {
  Mc6844 dma;
  dma.reset();
  CHECK_FALSE(dma.wants(1));
  prepare(dma, 2);
  dma.write(0x15, 0x02);
  CHECK(dma.wants(1));
  CHECK_FALSE(dma.wants(0)); // enabled, with nothing to move
  CHECK_FALSE(dma.wants(2));
  CHECK(dma.to_memory(1));
  CHECK(dma.address(1) == 0x0400);

  dma.moved(1);
  CHECK(dma.address(1) == 0x0401);
  CHECK(dma.peek(0x11) == 0x44); // busy
  CHECK_FALSE(dma.interrupt());
  dma.moved(1);
  CHECK_FALSE(dma.wants(1));
  CHECK(dma.interrupt());
  CHECK(dma.read(0x15) == 0x82);
  CHECK(dma.read(0x11) == 0x84); // the end, which the read clears
  CHECK(dma.read(0x11) == 0x04);
  CHECK_FALSE(dma.interrupt());
  CHECK(dma.read(0x06) == 0x00);
  CHECK(dma.read(0x07) == 0x00);
}

TEST_CASE("MC6844: the ways of the bytes and of the address", "[mc6844]") {
  Mc6844 dma;
  dma.reset();
  prepare(dma, 0x100);
  dma.write(0x11, 0x0D);
  CHECK_FALSE(dma.to_memory(1));
  dma.moved(1);
  CHECK(dma.address(1) == 0x03FF);
  CHECK(dma.read(0x04) == 0x03);
  CHECK(dma.read(0x05) == 0xFF);
  CHECK_FALSE(dma.interrupt());
  dma.write(0x14, 0x01);
  CHECK_FALSE(dma.wants(1));
}

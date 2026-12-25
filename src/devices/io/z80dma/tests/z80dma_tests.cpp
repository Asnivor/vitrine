// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z80dma/z80dma.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("Z80 DMA reads a fixed FDC port into incrementing RAM", "[x1][z80dma]") {
  vitrine::devices::Z80Dma dma;
  // B to A, two bytes to FFFF, increment A, fixed B at 0FFB, LOAD, ENABLE.
  for (int value : {0x79, 0xFF, 0xFF, 1, 0, 0x14, 0x28, 0x8D, 0xFB, 0x0F, 0xCF, 0x87}) {
    dma.write(static_cast<std::uint8_t>(value));
  }
  CHECK_FALSE(dma.ready(true));
  REQUIRE(dma.ready(false));
  CHECK(dma.source_io());
  CHECK_FALSE(dma.destination_io());
  CHECK(dma.source() == 0x0FFB);
  CHECK(dma.destination() == 0xFFFF);
  CHECK(dma.complete(1) == 8);
  CHECK(dma.source() == 0x0FFB);
  CHECK(dma.destination() == 0);
  dma.complete(2);
  CHECK_FALSE(dma.enabled());
}

TEST_CASE("Z80 DMA says in the vector that a block has ended, where asked to", "[z80dma]") {
  for (const bool asked : {true, false}) {
    vitrine::devices::Z80Dma dma;
    // A to B, one byte from 2100 to FF80, both incrementing; an interrupt at the end, vector A8; LOAD, FORCE READY,
    // ENABLE INTERRUPTS, ENABLE: what the TRS-80 Model II's boot disks test the chip with
    for (int value : {0x7D, 0x00, 0x21, 0x00, 0x00, 0x14, 0x10, 0xDD, 0x80, 0xFF, asked ? 0x32 : 0x12, 0xA8, 0x92, 0xCF,
                      0xB3, 0xAB, 0x87}) {
      dma.write(static_cast<std::uint8_t>(value));
    }
    REQUIRE(dma.ready(false));
    dma.complete(1);
    REQUIRE(dma.interrupt());
    CHECK(dma.acknowledge() == (asked ? 0xAC : 0xA8));
    CHECK_FALSE(dma.interrupt());
  }
}

TEST_CASE("Z80 DMA keeps its addresses and length through a reset command", "[z80dma][abc80][abc800]") {
  vitrine::devices::Z80Dma dma;
  // As the Luxor disk card sets it up: WR0 with all of its bytes, reset, WR1, WR2, WR4, WR5, load, B to A, load,
  // enable.
  for (int value :
       {0x7D, 0x00, 0x22, 0x01, 0x00, 0xC3, 0x14, 0x28, 0x95, 0x6B, 0x02, 0x8A, 0xCF, 0x01, 0xAF, 0xCF, 0x87}) {
    dma.write(static_cast<std::uint8_t>(value));
  }
  REQUIRE(dma.ready(true));
  CHECK(dma.source_io());
  CHECK(dma.source() == 0x006B);
  CHECK(dma.destination() == 0x2200);
  static_cast<void>(dma.complete(1));
  REQUIRE(dma.ready(true));
  CHECK(dma.destination() == 0x2201);
  static_cast<void>(dma.complete(2));
  CHECK_FALSE(dma.ready(true));
  CHECK_FALSE(dma.interrupt());
}

TEST_CASE("Z80 DMA interrupts as RDY becomes active, once each time", "[z80dma][abc80][abc800]") {
  vitrine::devices::Z80Dma dma;
  // Interrupts enabled (WR3), on ready (WR4's control byte), ready active high (WR5)
  for (int value : {0xA0, 0x91, 0x40, 0x8A}) {
    dma.write(static_cast<std::uint8_t>(value));
  }
  dma.watch_ready(false);
  CHECK_FALSE(dma.interrupt());
  dma.watch_ready(true);
  CHECK(dma.interrupt());
  static_cast<void>(dma.acknowledge());
  dma.watch_ready(true);
  CHECK_FALSE(dma.interrupt());
  dma.watch_ready(false);
  dma.watch_ready(true);
  CHECK(dma.interrupt());
}

TEST_CASE("Z80 DMA leaves RDY alone unless its interrupt is asked for", "[z80dma][abc80][abc800]") {
  vitrine::devices::Z80Dma dma;
  for (int value : {0x80, 0x91, 0x40, 0x8A}) {
    dma.write(static_cast<std::uint8_t>(value));
  }
  dma.watch_ready(true);
  CHECK_FALSE(dma.interrupt());
}

TEST_CASE("Z80 DMA as the ZX Spectrum Next has it: a prescaler, burst mode and exact lengths", "[specnext][z80dma]") {
  vitrine::devices::Z80Dma dma;
  dma.set_next(true);
  dma.set_exact_length(true);
  dma.reset();
  // A (8000, incrementing) to B (port FFDF, fixed), 2 bytes, prescaler 55, burst, LOAD, ENABLE
  for (int value : {0x7D, 0x00, 0x80, 2, 0, 0x54, 2, 0x68, 0x22, 55, 0xCD, 0xDF, 0xFF, 0x82, 0xCF, 0x87}) {
    dma.write(static_cast<std::uint8_t>(value));
  }
  REQUIRE(dma.enabled());
  CHECK(dma.prescaler() == 55);
  CHECK(dma.burst());
  CHECK_FALSE(dma.source_io());
  CHECK(dma.destination_io());
  CHECK(dma.source() == 0x8000);
  CHECK(dma.destination() == 0xFFDF);
  CHECK(dma.complete(1) == 4);
  CHECK(dma.enabled());
  CHECK(dma.source() == 0x8001);
  dma.complete(2);
  CHECK_FALSE(dma.enabled());

  // the Z80 DMA's port counts one more
  dma.set_exact_length(false);
  dma.write(0xCF);
  dma.write(0x87);
  dma.complete(1);
  dma.complete(2);
  CHECK(dma.enabled());
  dma.complete(3);
  CHECK_FALSE(dma.enabled());
}

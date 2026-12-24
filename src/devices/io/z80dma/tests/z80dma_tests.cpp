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

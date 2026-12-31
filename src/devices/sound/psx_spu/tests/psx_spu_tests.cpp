// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/sound/psx_spu/psx_spu.h"

#include <catch2/catch_test_macros.hpp>

#include <memory>

namespace {
using Spu = vitrine::devices::PsxSpu;

TEST_CASE("SPU manual transfers wrap in sound RAM and latch IRQ9", "[psx][psxspu]") {
  auto spu = std::make_unique<Spu>();
  spu->write(Spu::kAddress, 0xffff);
  spu->write(Spu::kIrqAddress, 0);
  for (unsigned i = 1; i <= 5; ++i) {
    spu->write(Spu::kData, i);
  }
  spu->write(Spu::kControl, 0x8050);
  CHECK(spu->read(Spu::kStatus) == 0);
  spu->advance(32);
  CHECK(spu->read(Spu::kStatus) == 0x410);
  spu->advance(4 * 32);
  CHECK(spu->ram().back() == 4);
  CHECK_FALSE(spu->irq());
  spu->advance(32);
  CHECK(spu->ram().front() == 5);
  CHECK(spu->read(Spu::kAddress) == 0xffff);
  CHECK(spu->read(Spu::kStatus) == 0x50);
  CHECK(spu->irq());
  spu->write(Spu::kControl, 0);
  CHECK_FALSE(spu->irq());
}

TEST_CASE("SPU DMA requests span complete FIFO blocks and preserve halfword order", "[psx][psxspu]") {
  auto spu = std::make_unique<Spu>();
  spu->write(Spu::kAddress, 0x200);
  spu->write(Spu::kControl, 0x20);
  spu->advance(32);
  REQUIRE(spu->request(true));
  for (unsigned i = 0; i < 16; ++i) {
    spu->dma_write(0x12340000 + i);
  }
  CHECK_FALSE(spu->request(true));
  CHECK(spu->until_request() == 1024);
  CHECK(spu->quiet() > 1024); // nothing interrupts, as no address is asked for
  spu->advance(1023);
  CHECK_FALSE(spu->request(true));
  CHECK(spu->until_request() == 1);
  spu->advance(1);
  CHECK(spu->request(true));
  CHECK(spu->until_request() == 0);
  CHECK(spu->ram()[0x81e] == 15);
  CHECK(spu->ram()[0x81f] == 0x1234);
  spu->write(Spu::kAddress, 0x200);
  spu->write(Spu::kControl, 0x30);
  spu->advance(32);
  CHECK(spu->until_request() == 1024);
  spu->advance(1023);
  CHECK_FALSE(spu->request(false));
  CHECK(spu->until_request() == 1);
  spu->advance(1);
  REQUIRE(spu->request(false));
  for (unsigned i = 0; i < 16; ++i) {
    CHECK(spu->dma_read() == 0x12340000 + i);
  }
  CHECK_FALSE(spu->request(false));
}

TEST_CASE("SPU ADPCM attack, loop flag, channel routing and release", "[psx][psxspu]") {
  auto spu = std::make_unique<Spu>();
  spu->write(Spu::kRamControl, 4);
  spu->write(Spu::kControl, 0xc000);
  spu->advance(32);
  spu->write(0x180, 0x3fff);
  spu->write(0x182, 0x3fff);
  spu->write(0x10, 0x3fff);
  spu->write(0x14, 0x1000);
  spu->write(0x16, 0x200);
  spu->write(0x18, 0x000f);
  spu->write(0x1a, 0x1fc0);
  spu->ram()[0x800] = 0x0700;
  for (unsigned i = 1; i < 8; ++i) {
    spu->ram()[0x800 + i] = 0x4444;
  }
  spu->write(0x188, 2);
  CHECK(spu->sample()[0] == 0);
  CHECK(spu->read(0x1c) == 14336);
  CHECK(spu->read(0x1e) == 0x200);
  for (unsigned i = 1; i < 28; ++i) {
    const auto sample = spu->sample();
    CHECK(sample[1] == 0);
    if (i > 5) {
      CHECK(sample[0] > 8000);
      CHECK(sample[0] < 8300);
      CHECK(spu->ram()[1024 + i] == sample[0] + 2);
    }
  }
  CHECK(spu->read(0x19c) == 2);
  spu->write(0x18c, 2);
  spu->sample();
  spu->sample();
  CHECK(spu->read(0x1c) == 0);
  CHECK(spu->sample()[0] == 0);
}

TEST_CASE("SPU captures CD samples independently of playback and flips halves", "[psx][psxspu]") {
  auto spu = std::make_unique<Spu>();
  spu->write(Spu::kRamControl, 4);
  spu->write(0x180, 0x2000);
  spu->write(0x182, 0x2000);
  spu->write(0x1b0, 0x4000);
  spu->write(0x1b2, 0x8000);
  CHECK(spu->sample({100, -200})[0] == 0);
  CHECK(spu->ram()[0] == 100);
  CHECK(spu->ram()[512] == 0xff38);
  spu->write(Spu::kControl, 1);
  spu->advance(32);
  const auto sample = spu->sample({100, -200});
  CHECK(sample[0] == 25);
  CHECK(sample[1] == 100);
  for (unsigned i = 2; i < 256; ++i) {
    spu->sample();
  }
  CHECK((spu->read(Spu::kStatus) & 0x800) != 0);
}

TEST_CASE("SPU reverb returns existing sound RAM when writes are inhibited", "[psx][psxspu]") {
  auto spu = std::make_unique<Spu>();
  spu->write(0x1a2, 0xffff);
  spu->write(0x180, 0x2000);
  spu->write(0x184, 0x4000);
  for (unsigned i = 0x3fffc; i < 0x40000; ++i) {
    spu->ram()[i] = 16000;
  }
  for (unsigned i = 0; i < 50; ++i) {
    spu->sample();
  }
  CHECK(spu->sample()[0] == 3999); // Even taps sum to 16382.
  CHECK(spu->sample()[0] == 4000);
  CHECK(spu->ram().back() == 16000);
}

} // namespace

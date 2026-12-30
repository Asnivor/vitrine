// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/video/huc6270/huc6270.h"

#include <catch2/catch_test_macros.hpp>

namespace {
using vitrine::devices::HuC6270;

void set_register(HuC6270& video, HuC6270::Register index, int value) {
  video.write(0, static_cast<std::uint8_t>(index));
  video.write(2, static_cast<std::uint8_t>(value));
  video.write(3, static_cast<std::uint8_t>(value >> 8));
}

TEST_CASE("HuC6270 VRAM word ports prefetch and increment", "[pcengine][huc6270]") {
  HuC6270 video;
  set_register(video, HuC6270::Cr, 0x800);
  set_register(video, HuC6270::Mawr, 7);
  set_register(video, HuC6270::Vwr, 0x1234);
  video.write(2, 0xaa);
  CHECK(video.vram_[39] == 0);
  video.write(3, 0xbb);
  set_register(video, HuC6270::Marr, 7);
  video.write(0, 2);
  CHECK(video.read(2) == 0x34);
  CHECK(video.read(2) == 0x34);
  CHECK(video.read(3) == 0x12);
  CHECK(video.read(2) == 0xaa);
  CHECK(video.read(3) == 0xbb);
}

TEST_CASE("HuC6270 keeps raster count across vertical sync", "[pcengine][huc6270]") {
  HuC6270 video;
  set_register(video, HuC6270::Cr, 4);
  set_register(video, HuC6270::Vpr, 0x0f02);
  set_register(video, HuC6270::Rcr, 319);
  // VSW=3 and VDS=17 put the reload at line 19. The comparison
  // 255 lines later falls on line 12 of the next 262-line frame.
  for (int line = 0; line < 274; ++line) {
    video.begin_line(line % 262);
    video.advance(341);
  }
  REQUIRE_FALSE(video.irq());
  video.begin_line(12);
  video.advance(28);
  REQUIRE(video.read(0) == HuC6270::Raster);
  set_register(video, HuC6270::Rcr, 64);
  video.begin_line(19);
  video.advance(28);
  REQUIRE(video.read(0) == HuC6270::Raster);
}

TEST_CASE("HuC6270 raster compare, access slots and live BYR", "[pcengine][huc6270]") {
  HuC6270 video;
  set_register(video, HuC6270::Cr, 0x8c);
  set_register(video, HuC6270::Vdr, 1);
  set_register(video, HuC6270::Rcr, 64);
  video.vram_[0] = 0x3001;
  video.vram_[16] = 0x8080;
  video.vram_[24] = 0x8080;
  video.vram_[20] = 0x40;
  video.begin_line(0);
  video.begin_line(2);
  video.advance(27);
  CHECK_FALSE(video.irq());
  video.advance(1);
  CHECK(video.read(0) == HuC6270::Raster);
  CHECK_FALSE(video.irq());
  video.begin_line(3);
  video.advance(24);
  CHECK(video.accessible());
  video.advance(1);
  CHECK_FALSE(video.accessible());
  CHECK(video.dots_[23] == 256);
  CHECK(video.dots_[24] == 0x3f);
  CHECK(video.dots_[25] == 0);
  CHECK(video.dots_[32] == 256);
  set_register(video, HuC6270::Byr, 3);
  video.begin_line(4);
  video.advance(24);
  CHECK(video.dots_[25] == 0x31);
  video.begin_line(5);
  CHECK(video.read(0) == HuC6270::Vblank);
}

TEST_CASE("HuC6270 VRAM DMA counts down including zero and cancels at display", "[pcengine][huc6270]") {
  HuC6270 video;
  set_register(video, HuC6270::Cr, 0x80);
  video.begin_line(0);
  video.vram_[4] = 1;
  video.vram_[3] = 2;
  set_register(video, HuC6270::Dcr, 6);
  set_register(video, HuC6270::Sour, 4);
  set_register(video, HuC6270::Desr, 7);
  set_register(video, HuC6270::Lenr, 1);
  video.advance(3);
  CHECK(video.vram_[7] == 1);
  CHECK(video.vram_[8] == 0);
  CHECK_FALSE(video.accessible());
  auto restored = video;
  video.advance(1);
  restored.advance(1);
  CHECK(restored.vram_[8] == 2);
  CHECK(video.vram_[8] == 2);
  CHECK(video.read(0) == HuC6270::CopyEnd);
  set_register(video, HuC6270::Lenr, 500);
  video.begin_line(3);
  CHECK_FALSE(video.dma());
  CHECK_FALSE(video.irq());
}

TEST_CASE("HuC6270 queued SATB, sprite priority, overflow and collision", "[pcengine][huc6270]") {
  HuC6270 video;
  set_register(video, HuC6270::Cr, 0xc3);
  set_register(video, HuC6270::Dcr, 1);
  set_register(video, HuC6270::Dvssr, 512);
  video.vram_[0] = 1;
  video.vram_[16] = 0x80;
  video.vram_[64] = 0xc000;
  for (int i = 0; i < 17; ++i) {
    video.vram_[512 + 4 * i] = 64;
    video.vram_[513 + 4 * i] = 32;
    video.vram_[514 + 4 * i] = 2;
    video.vram_[515 + 4 * i] = static_cast<std::uint16_t>(i == 0 ? 3 : 128);
  }
  video.begin_line(0);
  CHECK_FALSE(video.dma());
  video.begin_line(4);
  video.advance(511);
  CHECK(video.dma());
  video.advance(1);
  CHECK(video.read(0) == HuC6270::SatEnd);
  video.begin_line(0);
  video.begin_line(3);
  video.advance(24);
  CHECK(video.read(0) == HuC6270::Overflow);
  CHECK(video.dots_[24] == 1);
  CHECK(video.dots_[25] == 0x131);
  video.advance(1);
  CHECK(video.read(0) == HuC6270::Collision);
  video.satb_[64] = 0;
  video.begin_line(3);
  video.advance(24);
  CHECK_FALSE(video.irq());
}
} // namespace

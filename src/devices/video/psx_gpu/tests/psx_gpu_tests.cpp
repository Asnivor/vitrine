// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/video/psx_gpu/psx_gpu.h"

#include <catch2/catch_test_macros.hpp>

#include <initializer_list>
#include <memory>

namespace {
using vitrine::devices::PsxGpu;

void send(PsxGpu& gpu, std::initializer_list<unsigned> words) {
  for (auto word : words) {
    REQUIRE(gpu.gp0(word));
  }
  gpu.advance(2'000'000);
}

TEST_CASE("PlayStation GPU version queries latch and the first revision retains old data", "[psx][gpu]") {
  for (bool early : {true, false}) {
    auto gpu = std::make_unique<PsxGpu>(early);
    CHECK(gpu->status() == 0x14802000);
    send(*gpu, {0xe2001234});
    gpu->gp1(0x10000002);
    send(*gpu, {0xe2005678});
    CHECK(gpu->read() == 0x1234);
    gpu->gp1(0x10000007);
    CHECK(gpu->read() == (early ? 0x1234u : 2u));
  }
}

TEST_CASE("PlayStation interlaced fills preserve the displayed field unless DFE is set", "[psx][gpu][psxfield]") {
  auto gpu = std::make_unique<PsxGpu>();
  gpu->gp1(0x08000026);
  gpu->scan(32, 0);
  send(*gpu, {0x020000ff, 0, 0x20010});
  CHECK(gpu->vram()[0] == 0);
  CHECK(gpu->vram()[1024] == 31);
  gpu->scan(32, 1);
  send(*gpu, {0x0200ff00, 0, 0x20010});
  CHECK(gpu->vram()[0] == 992);
  CHECK(gpu->vram()[1024] == 31);
  send(*gpu, {0xe1000400, 0x02ff0000, 0, 0x20010});
  CHECK(gpu->vram()[0] == 31744);
  CHECK(gpu->vram()[1024] == 31744);
}

TEST_CASE("PlayStation VRAM transfer wraps X independently and respects masks", "[psx][gpu]") {
  auto gpu = std::make_unique<PsxGpu>();
  send(*gpu, {0xa0000000, 1023, 0x10003, 0x22228111, 0xffff3333});
  CHECK(gpu->vram()[1023] == 0x8111);
  CHECK(gpu->vram()[0] == 0x2222);
  CHECK(gpu->vram()[1] == 0x3333);
  CHECK(gpu->vram()[2] == 0);
  send(*gpu, {0xe6000003, 0xa0000000, 1023, 0x10002, 0x44445555});
  send(*gpu, {0xc0000000, 1023, 0x10002});
  CHECK((gpu->status() & 0x08000000) != 0);
  CHECK(gpu->read() == 0xc4448111);
  CHECK((gpu->status() & 0x08000000) == 0);
}

TEST_CASE("PlayStation quad blends each pixel on the shared diagonal once", "[psx][gpu]") {
  auto gpu = std::make_unique<PsxGpu>();
  send(*gpu, {0xe407ffff, 0xe1000020, 0x2a000008, 0, 4, 0x40000, 0x40004});
  for (unsigned y = 0; y <= 4; ++y) {
    for (unsigned x = 0; x <= 4; ++x) {
      CAPTURE(x, y);
      CHECK(gpu->vram()[y * 1024 + x] == (x < 4 && y < 4 ? 1 : 0));
    }
  }
}

TEST_CASE("PlayStation GPU four semi-transparency equations", "[psx][gpu]") {
  auto gpu = std::make_unique<PsxGpu>();
  constexpr unsigned kExpected[] = {14, 28, 12, 22};
  for (unsigned mode = 0; mode < 4; ++mode) {
    gpu->vram()[0] = 20;
    send(*gpu, {0xe1000000 | (mode << 5), 0x6a000040, 0});
    CHECK(gpu->vram()[0] == kExpected[mode]);
  }
}

TEST_CASE("PlayStation indexed sprites honour the window and transparent texels", "[psx][gpu]") {
  auto gpu = std::make_unique<PsxGpu>();
  gpu->vram()[2] = 3;
  gpu->vram()[1024 + 3] = 0x7c00;
  gpu->vram()[17] = 0x1234;
  // Replace bit 3 of U with one. CLUT begins at (0,1).
  send(*gpu, {0xe407ffff, 0xe2000401, 0x65000000, 16, 0x00400000, 0x10002});
  CHECK(gpu->vram()[16] == 0x7c00);
  CHECK(gpu->vram()[17] == 0x1234);
}

TEST_CASE("PlayStation polyline terminates at an endpoint boundary", "[psx][gpu]") {
  auto gpu = std::make_unique<PsxGpu>();
  send(*gpu, {0xe407ffff, 0x4800ff00, 0, 2, 0x20002, 0x50005000, 0x1f000000});
  CHECK(gpu->vram()[1] == 0x3e0);
  CHECK(gpu->vram()[2050] == 0x3e0);
  CHECK(gpu->irq());
  gpu->gp1(0x02000000);
  CHECK_FALSE(gpu->irq());
}

TEST_CASE("PlayStation display reads packed RGB across halfwords", "[psx][gpu]") {
  auto gpu = std::make_unique<PsxGpu>();
  send(*gpu, {0xa0000000, 0, 0x10003, 0x44332211, 0x6655});
  gpu->gp1(0x08000010);
  CHECK(gpu->pixel(0, 0) == 0xff000000);
  gpu->gp1(0x03000000);
  CHECK(gpu->pixel(0, 0) == 0xff112233);
  CHECK(gpu->pixel(1, 0) == 0xff445566);
}

} // namespace

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/dma.h"

#include <catch2/catch_test_macros.hpp>

namespace {
using vitrine::cores::psx::Dma;
using vitrine::cores::psx::Interrupts;

struct DmaBus {
  Dma dma;
  Interrupts irq;
  std::array<std::uint32_t, 64> ram{};
  std::array<std::uint32_t, 8> sent{};
  unsigned count = 0;
  bool request = true;
  bool space = true;
  bool gpu_fifo_space() const { return space; }

  bool dma_request(unsigned, bool) const { return request; }
  unsigned dma_limit() const { return 256; }
  unsigned mdec_destination(unsigned address) const { return address; }
  unsigned dma_cycles(unsigned, bool) const { return 1; }
  std::uint32_t dma_load(unsigned address) const { return ram[address / 4]; }
  void dma_store(unsigned address, std::uint32_t value) { ram[address / 4] = value; }
  void dma_send(unsigned, std::uint32_t value) { sent.at(count++) = value; }
  std::uint32_t dma_receive(unsigned channel) const { return channel; }

  void write(unsigned offset, std::uint32_t value) {
    dma.write(offset, value, 0xffffffff, irq);
  }

  unsigned step(unsigned clock) {
    return dma.step(*this, clock, irq);
  }
};

TEST_CASE("PlayStation OTC walks backwards and wins a DMA priority tie", "[psx]") {
  DmaBus bus;
  bus.write(Dma::kPriority, 0x08008000);
  bus.write(Dma::kInterrupt, 0xc00000);
  bus.write(0x30, 0);
  bus.write(0x34, 1);
  bus.write(0x38, 0x11000000);
  bus.write(0x60, 12);
  bus.write(0x64, 3);
  bus.write(0x68, 0x11000001);
  for (unsigned i = 0; i < 3; ++i) {
    CHECK(bus.step(i) == 1);
  }
  CHECK(bus.ram[3] == 8);
  CHECK(bus.ram[2] == 4);
  CHECK(bus.ram[1] == 0xffffff);
  CHECK(bus.ram[0] == 0);
  CHECK(bus.dma.read(0x60) == 12);
  CHECK(bus.dma.read(0x68) == 2);
  CHECK(bus.dma.read(Dma::kInterrupt) == 0xc0c00000);
  CHECK(bus.irq.status() == 8);
  bus.dma.write(Dma::kInterrupt, 0x40000000, 0xff000000, bus.irq);
  CHECK(bus.dma.read(Dma::kInterrupt) == 0xc00000);
  CHECK(bus.step(3) == 1);
  CHECK(bus.ram[0] == 3);
  CHECK(bus.step(4) == 0);
}

TEST_CASE("PlayStation GPU DMA follows empty nodes and stops at the full end marker", "[psx]") {
  DmaBus bus;
  bus.ram[0] = 16;
  bus.ram[4] = 0x02ffffff;
  bus.ram[5] = 0x12345678;
  bus.ram[6] = 0xabcdef01;
  bus.write(Dma::kPriority, 0x800);
  bus.write(0x28, 0x01000401);
  CHECK(bus.step(0) == 5);
  CHECK(bus.step(5) == 0);
  CHECK(bus.step(6) == 5);
  CHECK(bus.step(11) == 1);
  CHECK(bus.step(12) == 1);
  CHECK(bus.count == 2);
  CHECK(bus.sent[0] == bus.ram[5]);
  CHECK(bus.sent[1] == bus.ram[6]);
  CHECK(bus.dma.read(0x20) == 0xffffff);
  CHECK(bus.dma.read(0x28) == 0x401);
  CHECK(bus.dma.read(Dma::kInterrupt) == 0);
}

TEST_CASE("PlayStation DMA slice samples DREQ between blocks", "[psx]") {
  DmaBus bus;
  bus.write(Dma::kPriority, 0x800);
  bus.write(0x24, 0x20002);
  bus.write(0x28, 0x01000201);
  CHECK(bus.step(0) == 1);
  bus.request = false;
  bus.space = false;
  CHECK(bus.step(1) == 0);
  bus.space = true;
  CHECK(bus.step(1) == 1);
  CHECK(bus.step(2) == 0);
  CHECK(bus.dma.read(0x20) == 8);
  CHECK(bus.dma.read(0x24) == 0x10002);
  bus.request = true;
  CHECK(bus.step(3) == 1);
  CHECK(bus.step(4) == 1);
  CHECK(bus.dma.read(0x24) == 2);
  CHECK(bus.dma.read(0x20) == 16);
}

TEST_CASE("PlayStation chopped burst yields the programmed CPU window", "[psx]") {
  DmaBus bus;
  bus.write(Dma::kPriority, 0x8000);
  bus.write(0x34, 2);
  bus.write(0x38, 0x11200100);
  CHECK(bus.step(0) == 1);
  CHECK(bus.dma.read(0x34) == 1);
  CHECK(bus.dma.read(0x30) == 4);
  CHECK(bus.step(4) == 0);
  CHECK(bus.step(5) == 1);
  CHECK(bus.dma.read(0x34) == 0);
}

TEST_CASE("PlayStation DMA bad list pointer forces IRQ3 with the master mask clear", "[psx]") {
  DmaBus bus;
  bus.ram[0] = 0x800000;
  bus.write(Dma::kPriority, 0x800);
  bus.write(0x28, 0x01000401);
  CHECK(bus.step(0) == 5);
  CHECK(bus.step(5) == 0);
  CHECK(bus.step(6) == 1);
  CHECK(bus.irq.status() == 8);
  CHECK(bus.dma.read(Dma::kInterrupt) == 0x80008000);
  CHECK(bus.step(7) == 0);
}

} // namespace

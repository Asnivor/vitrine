// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Intel 8257 DMA controller: registers and reverse read/write mode, a memory-to-I/O transfer on
// channel 2 with HRQ/HLDA, terminal count and status, and the state round-trip.

#include "devices/io/i8257/i8257.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::I8257;
using vitrine::devices::I8257Host;

struct Host final : I8257Host {
  std::array<std::uint8_t, 0x10000> memory{};
  I8257* dma = nullptr;
  std::vector<std::pair<std::uint16_t, std::uint8_t>> io_writes;
  int io_channel = -1;
  int clear_channel_on_count = -1;
  int transfer_limit = -1;
  bool hrq = false;
  bool tc = false;
  int hrq_rising = 0;

  std::uint8_t dma_memory_read(std::uint16_t address) override { return memory[address]; }
  void dma_memory_write(std::uint16_t address, std::uint8_t value) override { memory[address] = value; }
  std::uint8_t dma_io_read(int, std::uint16_t) override { return 0; }
  void dma_io_write(int channel, std::uint16_t address, std::uint8_t value) override {
    io_channel = channel;
    io_writes.emplace_back(address, value);
    if (transfer_limit >= 0 && static_cast<int>(io_writes.size()) >= transfer_limit && dma != nullptr) {
      dma->set_dreq(channel, false);
    }
  }
  void dma_verify(int, std::uint16_t) override {}
  void dma_hrq(bool asserted) override {
    if (asserted && !hrq) {
      ++hrq_rising;
    }
    hrq = asserted;
    if (dma != nullptr) {
      dma->set_hlda(asserted);
    }
  }
  void dma_tc(bool asserted) override { tc = asserted; }
  void dma_dack(int, bool) override {}
};

void write_channel(I8257& dma, int channel, std::uint16_t address, std::uint16_t count, std::uint8_t mode_bits) {
  const int offset = channel * 2;
  dma.write(static_cast<std::uint16_t>(offset), static_cast<std::uint8_t>(address & 0xFF));
  dma.write(static_cast<std::uint16_t>(offset), static_cast<std::uint8_t>(address >> 8));
  dma.write(static_cast<std::uint16_t>(offset + 1), static_cast<std::uint8_t>(count & 0xFF));
  dma.write(static_cast<std::uint16_t>(offset + 1),
            static_cast<std::uint8_t>(((count >> 8) & 0x3F) | (mode_bits << 6)));
}

} // namespace

TEST_CASE("8257: registers and reverse read/write mode", "[i8257]") {
  Host host;
  I8257 dma(host);
  host.dma = &dma;
  dma.set_reverse_rw_mode(true);
  host.memory[0x1234] = 0x5A;
  // channel 2: address 1234h, count 0003h, mode 01 in the count's high byte
  write_channel(dma, 2, 0x1234, 3, 1);
  CHECK(dma.channel_address(2) == 0x1234);
  CHECK(dma.channel_count(2) == 3);
  CHECK(dma.channel_mode(2) == 2); // swapped to memory -> I/O
  // read the registers back in the same order
  CHECK(dma.read(4) == 0x34);
  CHECK(dma.read(4) == 0x12);
  CHECK(dma.read(5) == 0x03);
  CHECK(dma.read(5) == 0x40); // mode 01 as written
  // offsets mirror by low bits, and the mode register is exactly offset 8
  dma.write(0x10, 0x77); // channel 0 address low
  CHECK(dma.channel_address(0) == 0x0077);
}

TEST_CASE("8257: channel 2 memory-to-I/O transfer with HRQ/HLDA and terminal count", "[i8257]") {
  Host host;
  I8257 dma(host);
  host.dma = &dma;
  dma.set_reverse_rw_mode(true);
  for (int i = 0; i < 4; ++i) {
    host.memory[0x1000 + i] = static_cast<std::uint8_t>(0x11 * (i + 1));
  }
  write_channel(dma, 2, 0x1000, 3, 1);
  dma.write(8, 0x04); // channel 2 enabled
  host.transfer_limit = 4;
  CHECK_FALSE(dma.active());
  dma.set_dreq(2, true);
  CHECK(dma.active());
  int clocks = 0;
  while (dma.active() && clocks < 100) {
    dma.clock();
    ++clocks;
  }
  REQUIRE(clocks < 100);
  CHECK_FALSE(dma.active());
  CHECK(host.hrq_rising == 1);
  CHECK_FALSE(host.hrq);
  REQUIRE(host.io_writes.size() == 4);
  CHECK(host.io_channel == 2);
  for (int i = 0; i < 4; ++i) {
    CHECK(host.io_writes[static_cast<std::size_t>(i)].first == 0x1000 + i);
    CHECK(host.io_writes[static_cast<std::size_t>(i)].second == 0x11 * (i + 1));
  }
  CHECK(dma.channel_address(2) == 0x1004);
  // status: channel 2's terminal count bit was set; reading clears it
  CHECK(dma.status() == 0x04);
  CHECK(dma.read(8) == 0x04);
  CHECK(dma.status() == 0x00);
}

TEST_CASE("8257: a write transfer moves I/O bytes to memory", "[i8257]") {
  struct WriteHost final : I8257Host {
    I8257* dma = nullptr;
    std::array<std::uint8_t, 0x10000> memory{};
    std::vector<std::pair<std::uint16_t, std::uint8_t>> io_writes;
    std::uint8_t next = 0x20;
    std::uint8_t dma_memory_read(std::uint16_t) override { return 0; }
    void dma_memory_write(std::uint16_t address, std::uint8_t value) override {
      memory[address] = value;
      if (address == 0x2001 && dma != nullptr) {
        dma->set_dreq(0, false);
      }
    }
    std::uint8_t dma_io_read(int, std::uint16_t) override { return next++; }
    void dma_io_write(int, std::uint16_t, std::uint8_t) override {}
    void dma_verify(int, std::uint16_t) override {}
    void dma_hrq(bool asserted) override {
      if (dma != nullptr) {
        dma->set_hlda(asserted);
      }
    }
    void dma_tc(bool) override {}
    void dma_dack(int, bool) override {}
  };
  WriteHost host;
  I8257 dma(host);
  host.dma = &dma;
  write_channel(dma, 0, 0x2000, 1, 1); // mode 1: I/O -> memory (without reverse mode)
  dma.write(8, 0x01);                  // channel 0 enabled
  dma.set_dreq(0, true);
  int clocks = 0;
  while (dma.active() && clocks < 100) {
    dma.clock();
    ++clocks;
  }
  CHECK(clocks < 100);
  CHECK(host.memory[0x2000] == 0x20);
  CHECK(host.memory[0x2001] == 0x21);
  CHECK(dma.status() == 0x01);
}

TEST_CASE("8257: state round-trips", "[i8257]") {
  Host host;
  I8257 dma(host);
  host.dma = &dma;
  dma.set_reverse_rw_mode(true);
  host.memory[0x1000] = 0x42;
  write_channel(dma, 2, 0x1000, 0, 1);
  dma.write(8, 0x04);
  dma.set_dreq(2, true);
  host.transfer_limit = 1;
  for (int i = 0; i < 6; ++i) {
    dma.clock();
  }
  std::vector<std::byte> bytes;
  {
    auto writer = vitrine::emu::StateArchive::writer(bytes);
    dma.sync_state(writer);
  }
  Host other_host;
  I8257 copy(other_host);
  other_host.dma = &copy;
  {
    auto reader = vitrine::emu::StateArchive::reader(bytes);
    copy.sync_state(reader);
    reader.finish();
  }
  CHECK(copy.channel_address(2) == dma.channel_address(2));
  CHECK(copy.channel_count(2) == dma.channel_count(2));
  CHECK(copy.channel_mode(2) == dma.channel_mode(2));
  CHECK(copy.transfer_mode() == dma.transfer_mode());
  CHECK(copy.status() == dma.status());
  CHECK(copy.state() == dma.state());
}

TEST_CASE("8257: reset clears all channels, mode and status", "[i8257]") {
  Host host;
  I8257 dma(host);
  host.dma = &dma;
  dma.set_reverse_rw_mode(true);
  write_channel(dma, 1, 0x4321, 0x1234, 2);
  dma.write(8, 0x92);
  dma.set_dreq(1, true);
  dma.reset();

  // Reset clears every channel and the shared low/high toggle. The four channel counts become 0000h.
  for (int channel = 0; channel < 4; ++channel) {
    CHECK(dma.channel_address(channel) == 0x0000);
    CHECK(dma.channel_count(channel) == 0x0000);
    CHECK(dma.channel_mode(channel) == 0);
  }
  CHECK(dma.transfer_mode() == 0);
  CHECK(dma.status() == 0);
  CHECK_FALSE(dma.active());
  CHECK_FALSE(dma.hrq());
  CHECK_FALSE(dma.tc());
  CHECK_FALSE(host.hrq);
  CHECK_FALSE(host.tc);
  CHECK(dma.read(8) == 0);
  CHECK(dma.read(2) == 0);
  CHECK(dma.read(2) == 0);
}

TEST_CASE("8257: a saved wait state continues from the same transfer", "[i8257]") {
  struct StateHost final : I8257Host {
    std::array<std::uint8_t, 0x10000> memory{};
    int io_writes = 0;
    I8257* dma = nullptr;
    std::uint8_t dma_memory_read(std::uint16_t address) override { return memory[address]; }
    void dma_memory_write(std::uint16_t address, std::uint8_t value) override { memory[address] = value; }
    std::uint8_t dma_io_read(int, std::uint16_t) override { return 0x6D; }
    void dma_io_write(int channel, std::uint16_t /*address*/, std::uint8_t) override {
      ++io_writes;
      if (io_writes == 4 && dma != nullptr) {
        dma->set_dreq(channel, false);
      }
    }
    void dma_verify(int, std::uint16_t) override {}
    void dma_hrq(bool asserted) override {
      if (dma != nullptr) {
        dma->set_hlda(asserted);
      }
    }
    void dma_tc(bool) override {}
    void dma_dack(int, bool) override {}
  };
  StateHost host;
  I8257 dma(host);
  host.dma = &dma;
  host.memory[0x5000] = 0x11;
  write_channel(dma, 0, 0x5000, 3, 2);
  dma.write(8, 0x01);
  dma.set_dreq(0, true);
  dma.set_ready(false);
  dma.clock();
  dma.clock();
  dma.clock();
  dma.clock();
  dma.clock();
  REQUIRE(dma.state() == I8257::State::Sw);

  std::vector<std::byte> bytes;
  {
    auto writer = vitrine::emu::StateArchive::writer(bytes);
    dma.sync_state(writer);
  }
  StateHost other_host;
  I8257 copy(other_host);
  other_host.dma = &copy;
  {
    auto reader = vitrine::emu::StateArchive::reader(bytes);
    copy.sync_state(reader);
    reader.finish();
  }

  dma.set_ready(true);
  copy.set_ready(true);
  for (int i = 0; i < 40 && (dma.active() || copy.active()); ++i) {
    if (dma.active()) {
      dma.clock();
    }
    if (copy.active()) {
      copy.clock();
    }
  }
  CHECK(dma.channel_address(0) == copy.channel_address(0));
  CHECK(dma.channel_count(0) == copy.channel_count(0));
  CHECK(dma.status() == copy.status());
  CHECK(dma.state() == copy.state());
}

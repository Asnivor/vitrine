// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/dbdma/dbdma.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <vector>

using vitrine::devices::DbdmaChannel;

namespace {

constexpr std::uint32_t kControl = 0x00, kStatus = 0x04, kPointer = 0x0C, kWaitSelect = 0x18;
constexpr std::uint32_t kStart = 0x8000'8000, kHalt = 0x8000'0000, kWake = 0x1000'1000;
constexpr std::uint32_t kActive = 0x0400, kDead = 0x0800;
// commands, with their fields: i interrupts, b branches, w waits (3: always)
constexpr std::uint32_t kOutputLast = 0x1000'0000, kInputLast = 0x3000'0000, kStore = 0x4000'0000, kNop = 0x6000'0000,
                        kStop = 0x7000'0000, kInterrupts = 0x0030'0000, kBranches = 0x000C'0000,
                        kWaitsUnmet = 0x0002'0000;

struct Machine {
  std::array<std::uint8_t, 0x1000> memory{};
  std::vector<std::uint8_t> sent;
  std::vector<std::uint8_t> to_come;
  int interrupts = 0;
  bool ready = true;
  DbdmaChannel<Machine> channel{*this, 5};

  std::uint32_t dma_load(std::uint32_t address, int bytes) {
    std::uint32_t value = 0;
    for (int i = 0; i < bytes; ++i) {
      value |= static_cast<std::uint32_t>(memory.at(address + static_cast<std::uint32_t>(i))) << (8 * i);
    }
    return value;
  }
  void dma_store(std::uint32_t address, int bytes, std::uint32_t value) {
    for (int i = 0; i < bytes; ++i) {
      memory.at(address + static_cast<std::uint32_t>(i)) = static_cast<std::uint8_t>(value >> (8 * i));
    }
  }
  bool dma_request(int channel_number, bool input) const {
    return channel_number == 5 && ready && (!input || !to_come.empty());
  }
  std::uint8_t dma_from_device(int) {
    const std::uint8_t value = to_come.front();
    to_come.erase(to_come.begin());
    return value;
  }
  void dma_to_device(int, std::uint8_t value) { sent.push_back(value); }
  void dma_interrupt(int) { ++interrupts; }

  void command(std::uint32_t place, std::uint32_t operation, std::uint32_t address = 0, std::uint32_t argument = 0) {
    dma_store(place, 4, operation);
    dma_store(place + 4, 4, address);
    dma_store(place + 8, 4, argument);
  }
  void go(std::uint32_t place) {
    channel.write(kPointer, place);
    channel.write(kControl, kStart);
  }
};

} // namespace

TEST_CASE("DBDMA: a program moves bytes both ways, branches and stops", "[dbdma]") {
  Machine machine;
  machine.command(0x00, kOutputLast | kInterrupts | 4, 0x200);
  machine.command(0x10, kNop | kBranches, 0, 0x40);
  machine.command(0x40, kInputLast | 3, 0x300);
  machine.command(0x50, kStore | 4, 0x310, 0x1234'5678);
  machine.command(0x60, kStop);
  machine.dma_store(0x200, 4, 0x04030201);
  machine.go(0);
  CHECK(machine.sent == std::vector<std::uint8_t>{1, 2, 3, 4});
  CHECK(machine.interrupts == 1);
  CHECK(machine.dma_load(0x0C, 2) == 0); // nothing left
  CHECK((machine.channel.read(kStatus) & kActive) != 0);
  CHECK(machine.channel.read(kPointer) == 0x40); // waits for the device
  machine.to_come = {7, 8, 9};
  machine.channel.run();
  CHECK(machine.dma_load(0x300, 4) == 0x090807);
  CHECK(machine.dma_load(0x310, 4) == 0x1234'5678);
  CHECK((machine.channel.read(kStatus) & kActive) == 0);
}

TEST_CASE("DBDMA: a stopped channel says how much was left, and wakes at a new command", "[dbdma]") {
  Machine machine;
  machine.command(0x00, kInputLast | 8, 0x300);
  machine.command(0x10, kStop);
  machine.to_come = {1, 2, 3};
  machine.go(0);
  machine.channel.write(kControl, kHalt);
  CHECK(machine.dma_load(0x0C, 2) == 5);
  machine.go(0x10);
  CHECK((machine.channel.read(kStatus) & kActive) == 0);
  machine.command(0x10, kStore | 1, 0x320, 0xAA);
  machine.command(0x20, kStop);
  machine.channel.write(kControl, kWake);
  CHECK(machine.memory[0x320] == 0xAA);
}

TEST_CASE("DBDMA: a command waits for the device's bit, and one that doesn't exist kills the channel", "[dbdma]") {
  Machine machine;
  machine.channel.set_device_bits(0x20, 0x20);
  machine.channel.write(kWaitSelect, 0x0020'0000); // the bit to be 0
  machine.command(0x00, kNop | kWaitsUnmet);
  machine.command(0x10, 0xF000'0000);
  machine.go(0);
  CHECK(machine.channel.read(kPointer) == 0);
  machine.channel.set_device_bits(0x20, 0);
  machine.channel.run();
  CHECK(machine.channel.read(kPointer) == 0x10);
  CHECK((machine.channel.read(kStatus) & (kDead | kActive)) == kDead);
}

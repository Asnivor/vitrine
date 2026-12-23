// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8237/i8237.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

namespace {

struct Board {
  I8237A<> dma;
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(65536);
  std::vector<std::uint8_t> sent;
  std::uint8_t next = 0x10;
  std::vector<int> ends;

  std::uint8_t dma_memory_read(int, std::uint16_t address) { return memory[address]; }
  void dma_memory_write(int, std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  std::uint8_t dma_device_read(int) { return next++; }
  void dma_device_write(int, std::uint8_t value) { sent.push_back(value); }
  void dma_end(int channel) { ends.push_back(channel); }

  void program(int channel, std::uint8_t mode, std::uint16_t address, std::uint16_t count) {
    dma.write(0x0C, 0);
    dma.write(0x0B, static_cast<std::uint8_t>(mode | channel));
    dma.write(channel * 2, static_cast<std::uint8_t>(address));
    dma.write(channel * 2, static_cast<std::uint8_t>(address >> 8));
    dma.write(channel * 2 + 1, static_cast<std::uint8_t>(count));
    dma.write(channel * 2 + 1, static_cast<std::uint8_t>(count >> 8));
    dma.write(0x0A, static_cast<std::uint8_t>(channel));
  }
  // The CPU gives the bus up one clock after it is asked. Returns the clocks until the chip is idle.
  int run(int limit = 1000) {
    int clocks = 0;
    while (dma.active() && clocks < limit) {
      dma.set_hlda(dma.hrq());
      dma.clock(*this);
      ++clocks;
    }
    return clocks;
  }
};

} // namespace

TEST_CASE("8237: a single transfer a request", "[devices][i8237]") {
  Board board;
  board.program(2, 0x44, 0x1234, 1); // device to memory
  board.dma.set_dreq(2, true);
  // Idle, S0 and S1-S4.
  for (int i = 0; i < 6; ++i) {
    CHECK(board.dma.active());
    board.dma.set_hlda(board.dma.hrq());
    board.dma.clock(board);
  }
  CHECK_FALSE(board.dma.hrq()); // the bus is given back after each one
  CHECK(board.memory[0x1234] == 0x10);
  CHECK(board.ends.empty());
  board.run();
  CHECK(board.memory[0x1235] == 0x11);
  CHECK(board.ends == std::vector<int>{2});
  CHECK((board.dma.mask() & 4) != 0); // the channel masks itself
  CHECK_FALSE(board.dma.active());
  CHECK(board.dma.read(8) == 0x44);
  CHECK(board.dma.read(8) == 0x40); // reading clears the terminal count
  CHECK(board.dma.count(2) == 0xFFFF);
}

TEST_CASE("8237: block, demand, decrement and auto-initialise", "[devices][i8237]") {
  Board board;
  for (int i = 0; i < 4; ++i) {
    board.memory[static_cast<std::size_t>(0x200 - i)] = static_cast<std::uint8_t>(i + 1);
  }
  board.program(1, 0xB8, 0x200, 3); // block, down, auto-initialise, memory to device
  board.dma.set_dreq(1, true);
  board.dma.clock(board);
  board.dma.set_hlda(true);
  board.dma.clock(board);
  board.dma.set_dreq(1, false); // a block carries on without its request
  board.run();
  CHECK(board.sent == std::vector<std::uint8_t>{1, 2, 3, 4});
  CHECK(board.dma.address(1) == 0x200);
  CHECK(board.dma.count(1) == 3);
  CHECK((board.dma.mask() & 2) == 0);

  board.sent.clear();
  board.program(3, 0x08, 0x1FD, 9); // demand
  board.dma.set_dreq(3, true);
  for (int i = 0; i < 9; ++i) { // idle, S0, S1-S4 and S2-S4 again
    board.dma.set_hlda(board.dma.hrq());
    board.dma.clock(board);
  }
  board.dma.set_dreq(3, false);
  board.run();
  CHECK(board.sent.size() == 3); // the one under way when the request fell finishes
}

TEST_CASE("8237: READY stretches a transfer; compressed timing shortens it", "[devices][i8237]") {
  Board board;
  board.program(0, 0x98, 0, 9);
  board.dma.write(9, 4); // a software request
  const int normal = board.run();
  CHECK(normal == 2 + 1 + 10 * 3);
  board.dma.write(8, 0x08);
  board.dma.write(9, 4);
  CHECK(board.run() == 2 + 1 + 10 * 2);

  board.dma.write(8, 0);
  board.dma.write(9, 4);
  int waits = 0;
  int clocks = 0;
  while (board.dma.active()) {
    board.dma.set_hlda(board.dma.hrq());
    const bool wait = board.dma.state() == I8237A<>::State::k3;
    board.dma.set_ready(!wait);
    waits += wait ? 1 : 0;
    board.dma.clock(board);
    ++clocks;
  }
  CHECK(waits == 10);
  CHECK(clocks == normal + 10);
}

TEST_CASE("8237: a verify transfer acknowledges the device and moves nothing", "[devices][i8237]") {
  struct Listener : Board {
    int acknowledged = 0;
    void dma_device_verify(int channel) { acknowledged += channel == 1 ? 1 : 100; }
  } board;
  board.program(1, 0x80, 0x2000, 7); // block, verify
  board.dma.set_dreq(1, true);
  while (board.dma.active() && board.ends.empty()) {
    board.dma.set_hlda(board.dma.hrq());
    board.dma.clock(board);
  }
  CHECK(board.acknowledged == 8);
  CHECK(board.ends == std::vector<int>{1});
  CHECK(board.sent.empty());
  CHECK(board.next == 0x10);
  CHECK(board.memory[0x2000] == 0);
}

TEST_CASE("8237: priority, fixed and rotating", "[devices][i8237]") {
  const auto order = [](std::uint8_t command) {
    Board board;
    for (int channel = 0; channel < 4; ++channel) {
      board.program(channel, 0x50, 0, 0xFFFF);
      board.dma.set_dreq(channel, true);
    }
    board.dma.write(8, command);
    std::vector<int> served;
    while (served.size() < 5) {
      board.dma.set_hlda(board.dma.hrq());
      if (board.dma.state() == I8237A<>::State::k4) {
        served.push_back(board.dma.dack());
      }
      board.dma.clock(board);
    }
    return served;
  };
  CHECK(order(0x00) == std::vector<int>{0, 0, 0, 0, 0});
  CHECK(order(0x10) == std::vector<int>{0, 1, 2, 3, 0});
}

TEST_CASE("8237: memory to memory", "[devices][i8237]") {
  Board board;
  for (int i = 0; i < 8; ++i) {
    board.memory[static_cast<std::size_t>(0x100 + i)] = static_cast<std::uint8_t>(0xA0 + i);
  }
  board.program(0, 0x88, 0x100, 7);
  board.program(1, 0x84, 0x300, 7);
  board.dma.write(8, 0x01);
  board.dma.write(9, 0x04);
  board.run();
  CHECK(board.memory[0x300] == 0xA0);
  CHECK(board.memory[0x307] == 0xA7);
  CHECK(board.memory[0x308] == 0);
  CHECK(board.dma.read(0x0D) == 0xA7);
}

TEST_CASE("8237: cascade, disable and master clear", "[devices][i8237]") {
  Board board;
  board.program(0, 0xC0, 0, 0);
  board.dma.set_dreq(0, true);
  for (int i = 0; i < 20; ++i) {
    board.dma.set_hlda(board.dma.hrq());
    board.dma.clock(board);
  }
  CHECK(board.dma.dack() == 0);
  CHECK(board.dma.hrq());
  board.dma.set_dreq(0, false);
  board.dma.clock(board);
  CHECK_FALSE(board.dma.hrq());

  board.program(2, 0x44, 0x5678, 5);
  board.dma.write(8, 0x04);
  board.dma.set_dreq(2, true);
  CHECK_FALSE(board.dma.active());
  board.dma.write(0x0D, 0);
  CHECK(board.dma.mask() == 0x0F);
  CHECK(board.dma.address(2) == 0x5678);
}

TEST_CASE("8237: savestates", "[devices][i8237]") {
  Board board;
  board.program(1, 0x84, 0x400, 20);
  board.dma.set_dreq(1, true);
  for (int i = 0; i < 17; ++i) {
    board.dma.set_hlda(board.dma.hrq());
    board.dma.clock(board);
  }
  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  board.dma.sync_state(writer);
  Board copy;
  copy.memory = board.memory;
  copy.next = board.next;
  auto reader = emu::StateArchive::reader(state);
  copy.dma.sync_state(reader);
  CHECK(board.run() == copy.run());
  CHECK(board.memory == copy.memory);
}

} // namespace vitrine::devices

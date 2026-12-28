// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/i8089/i8089.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using vitrine::devices::I8089;
using vitrine::emu::StateArchive;

namespace {

constexpr std::uint32_t kConfiguration = 0x00100;
constexpr std::uint32_t kControl = 0x00200;
constexpr std::uint32_t kParameters = 0x00300;
constexpr std::uint32_t kTask = 0x00400;

struct Board {
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x100000);
  std::vector<std::uint8_t> ports = std::vector<std::uint8_t>(0x10000);
  std::array<bool, 2> interrupts{};
  I8089<Board> iop{*this};
  std::uint32_t request_port = 0x10000; // reading or writing it takes the request away

  Board() {
    iop.reset();
    memory[0xFFFF6] = 1;
    pointer(0xFFFF8, kConfiguration);
    memory[kConfiguration] = 1;
    pointer(kConfiguration + 2, kControl);
    pointer(kControl + 2, kParameters);
    pointer(kParameters, kTask);
    memory[kControl + 1] = 0xFF;
    iop.attention(0);
    run();
  }

  void pointer(std::uint32_t at, std::uint32_t to) {
    memory[at] = static_cast<std::uint8_t>(to & 0xFFU);
    memory[at + 1] = static_cast<std::uint8_t>(to >> 8);
    memory[at + 2] = 0;
    memory[at + 3] = 0;
  }
  void put(std::uint32_t at, std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      memory[at++] = static_cast<std::uint8_t>(byte);
    }
  }
  int run() {
    int clocks = 0;
    for (int steps = 0; steps < 10000 && iop.runnable(); ++steps) {
      clocks += iop.step();
    }
    return clocks;
  }
  int start() {
    memory[kControl] = 0x03;
    iop.attention(0);
    return run();
  }

  std::uint16_t iop_read(bool io, std::uint32_t address, bool word) {
    if (io && address == request_port) {
      iop.set_request(0, false);
    }
    const auto& space = io ? ports : memory;
    return static_cast<std::uint16_t>(space[address] | (word ? space[address + 1] << 8 : 0));
  }
  void iop_write(bool io, std::uint32_t address, std::uint16_t value, bool word) {
    if (io && address == request_port) {
      iop.set_request(0, false);
    }
    auto& space = io ? ports : memory;
    space[address] = static_cast<std::uint8_t>(value & 0xFFU);
    if (word) {
      space[address + 1] = static_cast<std::uint8_t>(value >> 8);
    }
  }
  void iop_interrupt(int channel, bool high) { interrupts[static_cast<std::size_t>(channel)] = high; }
};

} // namespace

TEST_CASE("8089: the first attention reads the configuration and clears busy", "[devices][i8089]") {
  Board board;
  CHECK(board.memory[kControl + 1] == 0);
  CHECK_FALSE(board.iop.runnable());
}

TEST_CASE("8089: a task block's arithmetic, jumps and halt", "[devices][i8089]") {
  Board board;
  // movi ix,3; loop: inc gc; dec ix; jnz ix,loop; movb [pp].8,gc; hlt
  board.put(kTask, {0xB1, 0x30, 0x03, 0x00, //
                    0x51, 0x30, 0x10, 0x00, // movi gc,10h
                    0x40, 0x38,             // inc gc
                    0xA0, 0x3C,             // dec ix
                    0xA8, 0x40, 0xF9,       // jnz ix,-7
                    0x42, 0x87, 0x08,       // movb [pp].8,gc
                    0x20, 0x48});           // hlt
  board.start();
  CHECK(board.memory[kParameters + 8] == 0x13);
  CHECK(board.memory[kControl + 1] == 0);
  CHECK_FALSE(board.iop.running(0));
}

TEST_CASE("8089: the interrupt is raised by SINTR and taken away by a command", "[devices][i8089]") {
  Board board;
  board.put(kTask, {0x40, 0x00, 0x20, 0x48}); // sintr; hlt
  board.start();
  CHECK_FALSE(board.interrupts[0]); // not enabled
  board.memory[kControl] = 0x13;
  board.iop.attention(0);
  board.run();
  CHECK(board.interrupts[0]);
  board.memory[kControl] = 0x08;
  board.iop.attention(0);
  board.run();
  CHECK_FALSE(board.interrupts[0]);
}

TEST_CASE("8089: a port's bytes become words in memory as each is asked for", "[devices][i8089]") {
  Board board;
  board.request_port = 0x46;
  board.ports[0x46] = 0x5A;
  // movi ga,46h; lpdi gb,0:1000h; movi bc,4; movi cc,8A08h | sync on source; wid 8,16; xfer; nop; hlt
  board.put(kTask, {0x11, 0x30, 0x46, 0x00,             //
                    0x31, 0x08, 0x00, 0x10, 0x00, 0x00, //
                    0x71, 0x30, 0x04, 0x00,             //
                    0xD1, 0x30, 0x08, 0x88,             //
                    0xA0, 0x00, 0x60, 0x00, 0x00, 0x00, 0x20, 0x48});
  board.start();
  REQUIRE(board.iop.transferring(0));
  for (int byte = 0; byte < 4; ++byte) {
    CHECK_FALSE(board.iop.runnable());
    board.ports[0x46] = static_cast<std::uint8_t>(0xA0 + byte);
    board.iop.set_request(0, true);
    board.run();
  }
  CHECK_FALSE(board.iop.transferring(0));
  CHECK(board.memory[0x1000] == 0xA0);
  CHECK(board.memory[0x1001] == 0xA1);
  CHECK(board.memory[0x1002] == 0xA2);
  CHECK(board.memory[0x1003] == 0xA3);
  CHECK(board.memory[kControl + 1] == 0);
}

TEST_CASE("8089: memory to memory takes eight clocks a word", "[devices][i8089]") {
  Board board;
  for (std::uint32_t index = 0; index < 0x100; ++index) {
    board.memory[0x2000 + index] = static_cast<std::uint8_t>(index ^ 0x5AU);
  }
  // lpdi ga,0:2000h; lpdi gb,0:3000h; movi bc,n; movi cc,C008h; wid 16,16; xfer; nop; hlt
  board.put(kTask, {0x11, 0x08, 0x00, 0x20, 0x00, 0x00, 0x31, 0x08, 0x00, 0x30, 0x00, 0x00, //
                    0x71, 0x30, 0x80, 0x00, 0xD1, 0x30, 0x08, 0xC0,                         //
                    0xE0, 0x00, 0x60, 0x00, 0x00, 0x00, 0x20, 0x48});
  const int half = board.start();
  board.memory[kTask + 14] = 0x00;
  board.memory[kTask + 15] = 0x01;
  const int whole = board.start();
  CHECK(whole - half == 0x40 * 8);
  for (std::uint32_t index = 0; index < 0x100; ++index) {
    REQUIRE(board.memory[0x3000 + index] == static_cast<std::uint8_t>(index ^ 0x5AU));
  }
}

TEST_CASE("8089: the external signal and a masked compare end a transfer", "[devices][i8089]") {
  Board board;
  SECTION("external, once the last byte is stored") {
    board.request_port = 0x46;
    // cc: port to memory, sync on source, external termination at +0
    board.put(kTask, {0x11, 0x30, 0x46, 0x00, 0x31, 0x08, 0x00, 0x10, 0x00, 0x00, //
                      0xD1, 0x30, 0x20, 0x88, 0xA0, 0x00, 0x60, 0x00, 0x00, 0x00, 0x20, 0x48});
    board.start();
    board.ports[0x46] = 0x77;
    board.iop.set_request(0, true);
    board.run();
    REQUIRE(board.iop.transferring(0));
    board.iop.set_terminate(0, true);
    board.run();
    CHECK_FALSE(board.iop.transferring(0));
    CHECK(board.memory[0x1000] == 0x77);
  }
  SECTION("a match") {
    board.put(0x2000, {1, 2, 3, 0x0D, 5});
    // mc: compare with 0Dh, every bit; cc: memory to memory, ends on a match
    board.put(kTask, {0x11, 0x08, 0x00, 0x20, 0x00, 0x00, 0x31, 0x08, 0x00, 0x30, 0x00, 0x00, //
                      0xF1, 0x30, 0x0D, 0xFF, 0xD1, 0x30, 0x01, 0xC0,                         //
                      0x80, 0x00, 0x60, 0x00, 0x00, 0x00, 0x20, 0x48});
    board.start();
    CHECK(board.memory[0x3003] == 0x0D);
    CHECK(board.memory[0x3004] == 0);
    CHECK_FALSE(board.iop.running(0));
  }
}

TEST_CASE("8089: a transfer goes on from a saved state", "[devices][i8089]") {
  Board board;
  board.request_port = 0x46;
  board.put(kTask, {0x11, 0x30, 0x46, 0x00, 0x31, 0x08, 0x00, 0x10, 0x00, 0x00, 0x71, 0x30, 0x02, 0x00, //
                    0xD1, 0x30, 0x08, 0x88, 0xA0, 0x00, 0x60, 0x00, 0x00, 0x00, 0x20, 0x48});
  board.start();
  board.ports[0x46] = 0x12;
  board.iop.set_request(0, true);
  board.run();
  std::vector<std::byte> state;
  auto writer = StateArchive::writer(state);
  board.iop.sync_state(writer);

  board.iop.reset();
  auto reader = StateArchive::reader(state);
  board.iop.sync_state(reader);
  board.ports[0x46] = 0x34;
  board.iop.set_request(0, true);
  board.run();
  CHECK(board.memory[0x1000] == 0x12);
  CHECK(board.memory[0x1001] == 0x34);
}

TEST_CASE("8089: a halt saves the place and resume continues after it", "[devices][i8089]") {
  Board board;
  // movi gc,1; hlt; inc gc; movb [pp].8,gc; hlt
  board.put(kTask, {0x51, 0x30, 0x01, 0x00, //
                    0x20, 0x48,             //
                    0x40, 0x38,             //
                    0x42, 0x87, 0x08,       //
                    0x20, 0x48});
  board.start();
  CHECK(board.memory[kParameters + 8] == 0);

  board.memory[kControl] = 0x06;
  board.iop.attention(0);
  board.run();
  CHECK(board.memory[kControl + 1] == 0);

  board.memory[kControl] = 0x05;
  board.iop.attention(0);
  board.run();
  // The saved task pointer resumes after the first HLT, and INC GC changes 1 to 2.
  CHECK(board.memory[kParameters + 8] == 2);
  CHECK(board.memory[kControl + 1] == 0);
  CHECK_FALSE(board.iop.running(0));
}

TEST_CASE("8089: a saved transfer continues in a second board", "[devices][i8089]") {
  Board first;
  Board second;
  first.request_port = 0x46;
  first.put(kTask, {0x11, 0x30, 0x46, 0x00, 0x31, 0x08, 0x00, 0x10, 0x00, 0x00, 0x71, 0x30, 0x02, 0x00, //
                    0xD1, 0x30, 0x08, 0x88, 0xA0, 0x00, 0x60, 0x00, 0x00, 0x00, 0x20, 0x48});
  first.start();
  first.ports[0x46] = 0x12;
  first.iop.set_request(0, true);
  first.run();

  std::vector<std::byte> state;
  auto writer = StateArchive::writer(state);
  first.iop.sync_state(writer);

  second.request_port = 0x46;
  second.memory = first.memory;
  second.iop.reset();
  auto reader = StateArchive::reader(state);
  second.iop.sync_state(reader);
  first.ports[0x46] = 0x34;
  second.ports[0x46] = 0x34;
  first.iop.set_request(0, true);
  second.iop.set_request(0, true);
  first.run();
  second.run();

  CHECK(first.memory[0x1000] == second.memory[0x1000]);
  CHECK(first.memory[0x1001] == second.memory[0x1001]);
  CHECK(first.memory[0x1000] == 0x12);
  CHECK(first.memory[0x1001] == 0x34);
  CHECK_FALSE(first.iop.transferring(0));
  CHECK_FALSE(second.iop.transferring(0));
}

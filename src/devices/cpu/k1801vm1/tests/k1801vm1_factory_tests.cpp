// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 1801VM1 against the test of the instructions that the makers of the Elektronika-60 wrote, ROM 791401. It tries
// all the instructions, their addressing and their flags in 83 parts, halts in the one that fails, and at the end of a
// pass writes a line to the terminal. The gate-level model of the chip (vm1_qbus.v of github.com/1801BM1/cpu11) passes
// it too, and says how long it takes.
//
// The program is a local file: tests/data/local/bk0010/pdp11-tests/791401.bin, from that repository's vm1/tst/org.

#include "devices/cpu/k1801vm1/k1801vm1.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::uint16_t kEntry = 0200;
constexpr std::uint16_t kFailure = 0402;
constexpr std::uint16_t kPart = 0404;
constexpr std::uint16_t kEndOfRam = 0160000;
constexpr std::uint16_t kTerminalStatus = 0177564;
constexpr std::uint16_t kTerminalOutput = 0177566;
constexpr std::uint16_t kHaltSaves = 0177676; // the first thing that HALT writes

// Memory that answers at once, and a terminal that is always ready.
struct Board {
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x10000);
  std::string output;
  std::int64_t started = 0;
  std::int64_t finished = 0; // the first character's write
  bool halted = false;

  static bool answers(int address) {
    const int even = address & 0xFFFE;
    return address < kEndOfRam || even == kTerminalStatus || even == kTerminalOutput;
  }

  std::int64_t read_reply(std::uint16_t address, std::int64_t strobe) {
    if (address == kEntry && started == 0) {
      started = strobe;
    }
    return answers(address) ? strobe + K1801Vm1<Board>::kReadAtOnce : kK1801NoReply;
  }
  std::int64_t write_reply(std::uint16_t address, std::int64_t strobe) {
    if (address == kHaltSaves) {
      halted = true;
    }
    return answers(address) ? strobe + K1801Vm1<Board>::kWriteAtOnce : kK1801NoReply;
  }
  std::uint16_t read_word(std::uint16_t address, std::int64_t /*time*/) const {
    constexpr std::uint16_t kReady = 0200;
    const std::size_t even = address & 0xFFFEu;
    if (even == kTerminalStatus) {
      return kReady;
    }
    return even < kEndOfRam ? static_cast<std::uint16_t>(ram[even] | (ram[even + 1] << 8)) : std::uint16_t{0};
  }
  void write_word(std::uint16_t address, std::uint16_t value, std::int64_t time) {
    write_byte(address & 0xFFFE, static_cast<std::uint8_t>(value & 0xFF), time);
    if (address < kEndOfRam) {
      ram[(address & 0xFFFEu) + 1] = static_cast<std::uint8_t>(value >> 8);
    }
  }
  void write_byte(std::uint16_t address, std::uint8_t value, std::int64_t time) {
    if (address < kEndOfRam) {
      ram[address] = value;
    } else if (address == kTerminalOutput) {
      if (output.empty()) {
        finished = time;
      }
      output += static_cast<char>(value);
    }
  }
  std::uint8_t interrupt_requests(std::int64_t /*time*/) const { return 0; }
  std::uint16_t take_interrupt(K1801Vm1Request /*request*/, std::int64_t /*time*/) const { return 0; }
  void bus_reset(std::int64_t /*time*/) {}
  void instruction(std::uint16_t /*pc*/) {}
};

} // namespace

TEST_CASE("1801VM1 passes the factory's test of its instructions (local)", "[k1801vm1][local]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/bk0010/pdp11-tests/791401.bin";
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    SKIP("The test program is missing: " << path.string());
  }
  const std::vector<char> program((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  Board board;
  REQUIRE(program.size() == 8192);
  std::ranges::transform(program, board.ram.begin(), [](char value) { return static_cast<std::uint8_t>(value); });
  // the processor starts at 0: JMP @#200
  constexpr std::uint16_t kJump = 0000137;
  board.write_word(0, kJump, 0);
  board.write_word(2, kEntry, 0);

  K1801Vm1<Board> cpu(board);
  cpu.power_on();
  const std::string line = "\r\n\x0Ek prohod"; // in the other alphabet: "K PROCHOD", the end of a pass
  constexpr int kMostSteps = 200'000;
  for (int count = 0; count < kMostSteps && !board.halted && board.output.size() < line.size(); ++count) {
    cpu.step();
  }
  INFO("part " << board.read_word(kPart, 0) << ", failure " << board.read_word(kFailure, 0));
  CHECK_FALSE(board.halted);
  CHECK(board.output == line);

  // the gate-level model's time between the first instruction's fetch and the first character
  constexpr std::int64_t kHalfClocks = 112'027;
  constexpr std::int64_t kStrobe = 4; // where in the bus cycle the time is taken
  const std::int64_t taken = board.finished - board.started;
  INFO(taken);
  CHECK(taken >= kHalfClocks - kStrobe);
  CHECK(taken <= kHalfClocks + kStrobe);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TEC-1 and TEC-1A: keying in, the display, the loudspeaker and programs from files.

#include "cores/boards/tests/board_tests.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::digits_shown;
using cores::testing::press_keys;
using cores::testing::TestMachine;

} // namespace

TEST_CASE("TEC-1 runs programs from files with every monitor", "[tec1]") {
  struct Board {
    const char* model;
    const char* monitor;
    std::uint16_t start;
  };
  for (const Board& board : {Board{"tec1", "1b", 0x0800}, Board{"tec1", "1", 0x0800}, Board{"tec1", "1a", 0x0800},
                             Board{"tec1", "2", 0x0900}, Board{"tec1a", "1b", 0x0900}}) {
    INFO(board.model << " MON-" << board.monitor);
    TestMachine machine("tec1", board.model, {{"monitor", std::string(board.monitor)}});
    cores::testing::check_board(machine);
    // LD HL,xx80; INC (HL); JR back to it
    const auto page = static_cast<std::uint8_t>(board.start >> 8);
    machine.insert("program", {0x21, 0x80, page, 0x34, 0x18, 0xFD}, "counter.bin");
    machine.run(150);
    CHECK(machine.peek(board.start) == 0x21);
    press_keys(machine, "GO");
    const auto counter = static_cast<std::uint16_t>(board.start + 0x80);
    machine.run(5);
    CHECK(cores::testing::counting(machine, counter));
  }
}

TEST_CASE("TEC-1 programs are keyed in", "[tec1]") {
  TestMachine machine("tec1", "tec1");
  machine.run(150);
  press_keys(machine, "3 E + 5 A");
  CHECK(machine.memory(0x800, 2) == std::vector<std::uint8_t>{0x3E, 0x5A});
  CHECK(digits_shown(machine) == "08015A");
}

TEST_CASE("TEC-1 replays exactly", "[tec1]") {
  TestMachine machine("tec1", "tec1");
  cores::testing::check_replay(machine, 160, [](int frame) -> std::vector<std::string> {
    static const std::vector<std::string> kKeys{"Key 3", "Key E",  "Key +", "Key 5", "Key A", "Key +", "Key 7",
                                                "Key 6", "Key AD", "Key 0", "Key 8", "Key 0", "Key 0", "Key GO"};
    const auto key = static_cast<std::size_t>(frame / 10);
    return frame % 10 < 5 && key < kKeys.size() ? std::vector<std::string>{kKeys[key]} : std::vector<std::string>{};
  });
}

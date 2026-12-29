// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SYM-1: SUPERMON on its keypad, programs from files, and tapes in the KIM-1's format.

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

// INC 0010, for ever
const std::vector<std::uint8_t> kCounter{0xE6, 0x10, 0x4C, 0x00, 0x02};

} // namespace

TEST_CASE("SYM-1 keys, display and running a program", "[sym1]") {
  for (const std::string monitor : {"11", "10"}) {
    INFO("SUPERMON " << monitor);
    TestMachine machine("sym1", "sym1", {{"monitor", monitor}});
    cores::testing::check_board(machine);
    machine.run(60);
    press_keys(machine, "CR"); // whichever key comes first tells the monitor where its owner is
    press_keys(machine, "MEM 2 0 0 CR E 6 1 0 4 C 0 0 0 2");
    CHECK(machine.memory(0x200, 5) == kCounter);
    press_keys(machine, "CR GO 2 0 0 CR");
    machine.run(5);
    CHECK(cores::testing::counting(machine, 0x10));
  }
}

TEST_CASE("SYM-1 programs from files start with GO and CR", "[sym1]") {
  TestMachine machine("sym1", "sym1");
  machine.insert("program", kCounter, "counter.bin");
  machine.run(60);
  press_keys(machine, "CR GO CR");
  machine.run(5);
  CHECK(cores::testing::counting(machine, 0x10));
}

TEST_CASE("SYM-1 replays exactly", "[sym1]") {
  TestMachine machine("sym1", "sym1");
  cores::testing::check_replay(machine, 160, [](int frame) -> std::vector<std::string> {
    static const std::vector<std::string> kKeys{"Key CR", "Key MEM", "Key 2", "Key 0", "Key 0",  "Key CR",
                                                "Key E",  "Key 6",   "Key 1", "Key 0", "Key CR", "Key GO",
                                                "Key 2",  "Key 0",   "Key 0", "Key CR"};
    const auto key = static_cast<std::size_t>(frame / 10);
    return frame % 10 < 5 && key < kKeys.size() ? std::vector<std::string>{kKeys[key]} : std::vector<std::string>{};
  });
}

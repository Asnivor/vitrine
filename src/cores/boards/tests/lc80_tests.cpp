// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The LC 80 in its four versions: keying in, running, the loudspeaker and programs from files.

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

// LD HL,2080; INC (HL); JR back to it
const std::vector<std::uint8_t> kCounter{0x21, 0x80, 0x20, 0x34, 0x18, 0xFD};

} // namespace

TEST_CASE("LC 80 keys, display and running a program", "[lc80]") {
  for (const std::string model : {"lc80", "lc80a", "lc80_2", "lc80e"}) {
    INFO(model);
    TestMachine machine("lc80", model, {{"ram", std::string("4")}});
    cores::testing::check_board(machine);
    machine.run(800); // its tune and its greeting
    press_keys(machine, "ADR 2 0 0 0 DAT 2 1 + 8 0 + 2 0 + 3 4 + 1 8 + F D");
    CHECK(machine.memory(0x2000, 6) == kCounter);
    press_keys(machine, "ADR 2 0 0 0 EX");
    machine.run(5);
    CHECK(cores::testing::counting(machine, 0x2080));
  }
}

TEST_CASE("LC 80 programs from files start with ADR and EX", "[lc80]") {
  TestMachine machine("lc80", "lc80");
  machine.insert("program", kCounter, "counter.bin");
  machine.run(800);
  CHECK(machine.memory(0x2000, 6) == kCounter);
  press_keys(machine, "ADR EX");
  machine.run(5);
  CHECK(cores::testing::counting(machine, 0x2080));
}

TEST_CASE("LC 80 replays exactly", "[lc80]") {
  TestMachine machine("lc80", "lc80");
  cores::testing::check_replay(machine, 160, [](int frame) -> std::vector<std::string> {
    static const std::vector<std::string> kKeys{"Key ADR", "Key 2", "Key 0", "Key 0", "Key 0", "Key DAT",
                                                "Key 2",   "Key 1", "Key +", "Key 8", "Key 0", "Key +",
                                                "Key ADR", "Key 2", "Key 0", "Key 0"};
    const auto key = static_cast<std::size_t>(frame / 10);
    return frame % 10 < 5 && key < kKeys.size() ? std::vector<std::string>{kKeys[key]} : std::vector<std::string>{};
  });
}

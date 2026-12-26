// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The ET-3400: Heath's monitor on its keys, both models' memory, and programs from files.

#include "cores/boards/tests/board_tests.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <tuple>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::digits_shown;
using cores::testing::press_keys;
using cores::testing::TestMachine;

// The manual's example: REDIS, then OUTBYT three times, shows 123456; WAI ends it.
const std::vector<std::uint8_t> kNumbers{0xBD, 0xFC, 0xBC, 0x86, 0x12, 0xBD, 0xFE, 0x20, 0x86, 0x34,
                                         0xBD, 0xFE, 0x20, 0x86, 0x56, 0xBD, 0xFE, 0x20, 0x3E};

} // namespace

TEST_CASE("ET-3400 keys, display and running a program", "[et3400]") {
  TestMachine machine("et3400", "et3400");
  cores::testing::check_board(machine);
  machine.run(20);
  // "CPU UP" has letters that aren't numbers; AUTO shows the address and takes bytes
  press_keys(machine, "A 0 0 0 0 8 6 4 2 C 6 3 7");
  CHECK(machine.memory(0, 4) == std::vector<std::uint8_t>{0x86, 0x42, 0xC6, 0x37});
  press_keys(machine, "RESET E 0 0 0 1");
  machine.run(5);
  CHECK(digits_shown(machine) == "000142");
  press_keys(machine, "F");
  machine.run(5);
  CHECK(digits_shown(machine) == "0002C6");
  // single steps from 0000: PC, CHAN, the address, then SS twice
  press_keys(machine, "RESET 3 C 0 0 0 0 8 8 RESET 1");
  machine.run(5);
  CHECK(digits_shown(machine).substr(4) == "42");
  press_keys(machine, "RESET 2");
  machine.run(5);
  CHECK(digits_shown(machine).substr(4) == "37");
}

TEST_CASE("ET-3400 memory by model", "[et3400]") {
  for (const auto& [model, ram, wanted] : {std::tuple{"et3400", "256", "0100FF"}, std::tuple{"et3400", "512", "010000"},
                                           std::tuple{"et3400a", "256", "010000"}}) {
    INFO(model << ' ' << ram);
    TestMachine machine("et3400", model, {{"ram", std::string(ram)}});
    machine.run(20);
    press_keys(machine, "E 0 1 0 0");
    machine.run(5);
    CHECK(digits_shown(machine) == wanted);
  }
}

TEST_CASE("ET-3400 programs from files", "[et3400]") {
  TestMachine machine("et3400", "et3400");
  machine.insert("program", kNumbers, "numbers.bin");
  machine.run(30);
  CHECK(machine.memory(0, kNumbers.size()) == kNumbers);
  press_keys(machine, "D 0 0 0 0");
  machine.run(10);
  CHECK(digits_shown(machine) == "123456");
}

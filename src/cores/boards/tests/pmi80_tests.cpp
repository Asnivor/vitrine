// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PMI-80: the monitor on its keys, programs from files, and the tape.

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

// LXI H,1C80; INR M; JMP back to it
const std::vector<std::uint8_t> kCounter{0x21, 0x80, 0x1C, 0x34, 0xC3, 0x03, 0x1C};

} // namespace

TEST_CASE("PMI-80 keys, display and running a program", "[pmi80]") {
  TestMachine machine("pmi80", "pmi80");
  cores::testing::check_board(machine);
  machine.run(20);
  press_keys(machine, "RE M M 1 C 0 0 = 2 1 = 8 0 = 1 C = 3 4 = C 3 = 0 3 = 1 C =");
  CHECK(machine.memory(0x1C00, 7) == kCounter);
  press_keys(machine, "RE EX EX 1 C 0 0 =");
  machine.run(5);
  CHECK(cores::testing::counting(machine, 0x1C80));
}

TEST_CASE("PMI-80 programs from files", "[pmi80]") {
  TestMachine machine("pmi80", "pmi80");
  machine.insert("program", kCounter, "counter.bin");
  machine.run(30);
  CHECK(machine.memory(0x1C00, 7) == kCounter);
}

TEST_CASE("PMI-80 replays exactly", "[pmi80]") {
  TestMachine machine("pmi80", "pmi80");
  cores::testing::check_replay(machine, 160, [](int frame) -> std::vector<std::string> {
    static const std::vector<std::string> kKeys{"Key RE", "Key M", "Key 1", "Key C", "Key 0", "Key 0", "Key =",
                                                "Key 2",  "Key 1", "Key =", "Key 8", "Key 0", "Key =", "Key EX"};
    const auto key = static_cast<std::size_t>(frame / 10);
    return frame % 10 < 5 && key < kKeys.size() ? std::vector<std::string>{kKeys[key]} : std::vector<std::string>{};
  });
}

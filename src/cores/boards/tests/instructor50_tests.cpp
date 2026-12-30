// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Instructor 50: USE on its keypad, breakpoints, single steps, the user's port and programs from files.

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

// at 0: LODA,R0 0100; ADDI,R0 1; STRA,R0 0100; BCTA,UN 0
const std::vector<std::uint8_t> kCounter{0x0C, 0x01, 0x00, 0x84, 0x01, 0xCC, 0x01, 0x00, 0x1F, 0x00, 0x00};

} // namespace

TEST_CASE("Instructor 50 keys, display and running a program", "[instructor50]") {
  TestMachine machine("instructor50", "instructor50");
  cores::testing::check_board(machine);
  machine.run(30);
  press_keys(machine, "MEM 0 ENT/NXT 0 C ENT/NXT 0 1 ENT/NXT 0 0 ENT/NXT");
  CHECK(machine.memory(0, 3) == std::vector<std::uint8_t>{0x0C, 0x01, 0x00});
  press_keys(machine, "MON"); // (it keeps the place that it stops at, so the program and its own come after)
  machine.insert("program", kCounter, "counter.bin");
  machine.run(3);
  press_keys(machine, "RUN");
  machine.run(5);
  CHECK(cores::testing::counting(machine, 0x100));
  press_keys(machine, "MON");
  const auto stopped = machine.peek(0x100);
  machine.run(5);
  CHECK(machine.peek(0x100) == stopped);
}

TEST_CASE("Instructor 50 steps through a program", "[instructor50]") {
  TestMachine machine("instructor50", "instructor50");
  machine.insert("program", kCounter, "counter.bin");
  machine.run(30);
  const auto next = [&machine] { return machine.peek(0x17E8) * 256 + machine.peek(0x17E9); };
  for (const int address : {0x0003, 0x0005, 0x0008, 0x0000, 0x0003}) {
    press_keys(machine, "STEP");
    CHECK(next() == address);
  }
  CHECK(machine.peek(0x100) == 1);
}

TEST_CASE("Instructor 50 switches and lights", "[instructor50]") {
  for (const std::string port : {"extended", "data", "memory"}) {
    INFO(port);
    TestMachine machine("instructor50", "instructor50", {{"port", port}});
    // reads the port, writes it back and to 0100
    std::vector<std::uint8_t> program = port == "extended" ? std::vector<std::uint8_t>{0x54, 0x07, 0xD4, 0x07}
                                        : port == "data"
                                            ? std::vector<std::uint8_t>{0x70, 0xF0}
                                            : std::vector<std::uint8_t>{0x0C, 0x0F, 0xFF, 0xCC, 0x0F, 0xFF};
    program.insert(program.end(), {0xCC, 0x01, 0x00, 0x1F, 0x00, 0x00});
    machine.insert("program", program, "port.bin");
    machine.run(30);
    press_keys(machine, "RUN");
    CHECK(machine.peek(0x100) == 0);
    machine.press({"Switch 7"});
    machine.press({"Switch 0"});
    CHECK(machine.peek(0x100) == 0x81);
    machine.press({"Switch 7"});
    CHECK(machine.peek(0x100) == 0x01);
  }
}

TEST_CASE("Instructor 50 interrupts go through 0007", "[instructor50]") {
  TestMachine machine("instructor50", "instructor50");
  // CPSU 20; here: BCTR,UN here ... 0007: ADDI,R0 1; STRA,R0 0100; RETE,UN
  machine.insert("program", {0x74, 0x20, 0x1B, 0x7E, 0xC0, 0xC0, 0xC0, 0x84, 0x01, 0xCC, 0x01, 0x00, 0x37}, "irq.bin");
  machine.run(30);
  press_keys(machine, "RUN");
  const auto before = machine.peek(0x100);
  press_keys(machine, "INT");
  const auto after = machine.peek(0x100);
  CHECK(after != before);
  press_keys(machine, "INT");
  CHECK(machine.peek(0x100) == static_cast<std::uint8_t>(after + 1));
}

TEST_CASE("Instructor 50 PGM files", "[instructor50]") {
  std::vector<std::uint8_t> pgm(0x180, 0xC0);
  pgm[0] = 0xC5;
  pgm[1] = 0x01;
  pgm[2] = 0x02;
  TestMachine machine("instructor50", "instructor50");
  machine.insert("program", pgm, "nothing.pgm");
  machine.run(30);
  CHECK(machine.memory(0, 3) == std::vector<std::uint8_t>{0x1F, 0x01, 0x02});
  CHECK(machine.memory(0x17E8, 2) == std::vector<std::uint8_t>{0x01, 0x02});
}

TEST_CASE("Instructor 50 replays exactly", "[instructor50]") {
  TestMachine machine("instructor50", "instructor50");
  cores::testing::check_replay(machine, 160, [](int frame) -> std::vector<std::string> {
    static const std::vector<std::string> kKeys{"Key MEM",     "Key 0", "Key ENT/NXT", "Key 0",       "Key C",
                                                "Key ENT/NXT", "Key 0", "Key 1",       "Key ENT/NXT", "Key RUN"};
    const auto key = static_cast<std::size_t>(frame / 10);
    return frame % 10 < 5 && key < kKeys.size() ? std::vector<std::string>{kKeys[key]} : std::vector<std::string>{};
  });
}

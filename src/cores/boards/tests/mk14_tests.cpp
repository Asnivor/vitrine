// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MK14: keying in, running, the VDU and programs from files.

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

// LDI 0F; XPAH P2; LDI 80; XPAL P2; ILD 0(P2); JMP back to it
const std::vector<std::uint8_t> kCounter{0xC4, 0x0F, 0x36, 0xC4, 0x80, 0x32, 0xAA, 0x00, 0x90, 0xFC};
const std::filesystem::path kSoftware = cores::testing::kLocalData / "boards/mk14_quik/mk14_quik";

} // namespace

TEST_CASE("MK14 keys, display and running a program", "[mk14]") {
  for (const std::string monitor : {"2", "1"}) {
    INFO("SCIOS V" << monitor);
    TestMachine machine("mk14", "mk14", {{"monitor", monitor}});
    cores::testing::check_board(machine);
    machine.run(30);
    press_keys(machine, monitor == "2" ? "0 F 2 0 TERM C 4 TERM" : "MEM 0 F 2 0 TERM C 4 TERM MEM", 10, 10);
    CHECK(machine.peek(0xF20) == 0xC4);
    machine.press({"Key RESET"});
    machine.insert("program", kCounter, "counter.bin");
    machine.run(5);
    press_keys(machine, "GO TERM", 10, 10);
    CHECK(cores::testing::counting(machine, 0xF80));
  }
}

TEST_CASE("MK14 with its VDU runs Falling Man (local)", "[mk14][local]") {
  TestMachine machine("mk14", "mk14", {{"vdu", true}, {"ram", std::string("2176")}});
  auto settings = machine.session().settings();
  settings.set("vdu_page", std::string("B")); // where it draws, in dots
  settings.set("vdu_mode", std::string("graphics"));
  machine.session().put_settings(settings);
  machine.run(30);
  const auto before = machine.picture();
  machine.insert_file("program", kSoftware / "fallman/fallman.bin");
  machine.run(5);
  press_keys(machine, "GO TERM", 10, 10);
  machine.run(50);
  CHECK(machine.rows_changed(before) > 30); // the men's part of the screen
}

TEST_CASE("MK14 replays exactly", "[mk14]") {
  TestMachine machine("mk14", "mk14");
  cores::testing::check_replay(machine, 160, [](int frame) -> std::vector<std::string> {
    static const std::vector<std::string> kKeys{"Key MEM", "Key 0", "Key F",    "Key 2",   "Key 0",     "Key TERM",
                                                "Key C",   "Key 4", "Key TERM", "Key MEM", "Key ABORT", "Key GO"};
    const auto key = static_cast<std::size_t>(frame / 10);
    return frame % 10 < 5 && key < kKeys.size() ? std::vector<std::string>{kKeys[key]} : std::vector<std::string>{};
  });
}

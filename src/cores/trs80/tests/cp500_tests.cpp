// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Prologica's CP-500: the ROM's question, its BASIC, and the monitor that lies beneath the keyboard and the screen.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

std::string screen(TestMachine& machine) {
  constexpr std::size_t kSize = 64 * 16;
  constexpr std::uint16_t kScreen = 0x3C00;
  const auto memory = machine.memory(kScreen, kSize);
  return {memory.begin(), memory.end()};
}

bool shows(TestMachine& machine, std::string_view text) { return screen(machine).find(text) != std::string::npos; }

void wait_for(TestMachine& machine, std::string_view text, int frames = 600) {
  const bool there = machine.run_until([&] { return shows(machine, text); }, frames);
  INFO(screen(machine));
  REQUIRE(there);
  machine.run(20);
}

// Break, held from the start, keeps the ROM from asking for a disk.
void to_question(TestMachine& machine) {
  machine.press({"Key Break"}, 150);
  wait_for(machine, "BASIC (S ou N)");
}

void to_basic(TestMachine& machine) {
  to_question(machine);
  machine.press({"Key S"});
  wait_for(machine, "Cass?");
  machine.press({"Key B"}); // "baixa": 500 baud
  wait_for(machine, "Mem. usada");
  machine.press({"Key Enter"});
  wait_for(machine, "READY");
}

} // namespace

TEST_CASE("CP-500: S answers the ROM's question with BASIC", "[trs80][cp500][local]") {
  TestMachine machine("trs80", "CP500");
  to_basic(machine);
  CHECK(shows(machine, "PROLOGICA"));
  machine.type("A");
  machine.press_shifted("Key Shift", "Key Minus");
  machine.type("6000\n");
  machine.type("PRINT A 7\n");
  wait_for(machine, "6000  7");
  CHECK(machine.lit_pixels() > 500);
  cores::testing::check_controls(machine);
}

TEST_CASE("CP-500: N answers it with the monitor", "[trs80][cp500][local]") {
  TestMachine machine("trs80", "CP500");
  to_question(machine);
  machine.press({"Key N"});
  wait_for(machine, "MONITOR VERSAO 1.1");
  wait_for(machine, ">");
  CHECK_FALSE(shows(machine, "Cass?"));
}

TEST_CASE("CP-500: a run replays from a savestate", "[trs80][cp500][local]") {
  TestMachine machine("trs80", "CP500");
  cores::testing::check_replay(machine, 900, [](int frame) -> std::vector<std::string> {
    constexpr int kStart = 400;
    return frame >= kStart && frame < kStart + 5 ? std::vector<std::string>{"Key S"} : std::vector<std::string>{};
  });
}

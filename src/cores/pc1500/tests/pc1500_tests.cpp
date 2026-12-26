// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PC-1500 with Sharp's ROM: its first question, BASIC's arithmetic, the memory that each module gives, a program
// stopped by the ON key, the power keys, and a replay from a state.

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::check_controls;
using cores::testing::TestMachine;

// The line on the display, which the system keeps as 26 characters at 7A10.
std::string shown(TestMachine& machine) {
  std::string text;
  for (std::uint16_t at = 0x7A10; at < 0x7A10 + 26; ++at) {
    text += static_cast<char>(machine.peek(at, "RAM"));
  }
  return text;
}

void type(TestMachine& machine, std::string_view script, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "pc1500");
  typist.type(script);
  for (int frame = 0; frame < frames; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
}

// The machine asks "NEW0? :CHECK" when its memory is new: CL and NEW0 answer it.
void start(TestMachine& machine) {
  machine.run(100);
  type(machine, "{Key CL}NEW{Key 0}\n", 130);
}

} // namespace

TEST_CASE("PC-1500: the first question, and BASIC's arithmetic", "[pc1500][local]") {
  TestMachine machine("pc1500", "");
  check_controls(machine);
  machine.run(100);
  CHECK(shown(machine).find("NEW0? :CHECK") != std::string::npos);
  CHECK(machine.lit_pixels() > 100);
  type(machine, "{Key CL}NEW{Key 0}\n", 130);
  CHECK(shown(machine)[0] == '>');
  type(machine, "PRINT 355/113\n", 400);
  INFO(shown(machine));
  CHECK(shown(machine).find("3.14159292") != std::string::npos);
  // the marks that only SHIFT gives, which is a key of its own before the other
  type(machine, "A$=\"a;B\":PRINT A$,LEN A$\n", 700);
  INFO(shown(machine));
  CHECK(shown(machine).find("a;B") != std::string::npos);
  CHECK(shown(machine).find('3') != std::string::npos);
}

TEST_CASE("PC-1500: each module's memory", "[pc1500][local]") {
  const std::pair<const char*, const char*> kModules[] = {
      {"none", "1850"}, {"ce151", "5946"}, {"ce155", "10042"}, {"ce161", "18234"}};
  for (const auto& [module, bytes] : kModules) {
    TestMachine machine("pc1500", "", {{"memory", module}});
    start(machine);
    type(machine, "MEM\n", 150);
    INFO(module << ": " << shown(machine));
    CHECK(shown(machine).find(bytes) != std::string::npos);
  }
}

TEST_CASE("PC-1500: a program sounds and counts until ON breaks it; OFF and ON keep it", "[pc1500][local]") {
  TestMachine machine("pc1500", "");
  start(machine);
  type(machine, "10 BEEP 1:FOR I=1 TO 9999:NEXT I\n{Key MODE}RUN\n", 1100);
  machine.press({"Key ON"}, 10, 40);
  INFO(shown(machine));
  CHECK(shown(machine).find("BREAK IN 10") != std::string::npos);
  const int lit = machine.lit_pixels();
  CHECK(lit > 0);
  machine.press({"Key OFF"}, 10, 40);
  CHECK(machine.lit_pixels() < lit); // the glass is blank
  machine.press({"Key ON"}, 10, 60);
  type(machine, "{Key MODE}LIST\n", 200);
  INFO(shown(machine));
  CHECK(shown(machine).find("10:BEEP 1") != std::string::npos);
}

TEST_CASE("PC-1500: a replay from a state", "[pc1500][local]") {
  TestMachine machine("pc1500", "");
  start(machine);
  cores::testing::check_replay(machine, 200, [](int frame) {
    return frame >= 20 && frame < 40 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

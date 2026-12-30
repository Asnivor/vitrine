// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Transam Triton: each level starts, BASIC runs a program, a program comes back from a tape, and states replay.

#include "cores/shared/tests/test_machine.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;

// The picture's RAM as it is, so a page that has scrolled is turned.
std::string screen_text(TestMachine& machine) {
  constexpr std::uint16_t kPicture = 0x1000;
  constexpr int kColumns = 64;
  constexpr int kRows = 16;
  std::string text;
  for (int row = 0; row < kRows; ++row) {
    for (int column = 0; column < kColumns; ++column) {
      const int code = machine.peek(static_cast<std::uint16_t>(kPicture + row * kColumns + column)) & 0x7F;
      text += code >= 0x20 ? static_cast<char>(code) : ' ';
    }
    text += '\n';
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) { return screen_text(machine).find(text) != std::string::npos; }

} // namespace

TEST_CASE("Triton: every level starts (local)", "[triton]") {
  struct Level {
    const char* id;
    const char* banner;
  };
  for (const Level& level : {Level{"l4.1", "TRITON READY"}, Level{"l5.1", "HUMBUG V5.1"}, Level{"l5.2", "HUMBUG V5.2"},
                             Level{"l7.2", "TRITON V7.2"}}) {
    CAPTURE(level.id);
    TestMachine machine("triton", level.id);
    machine.run(400); // the first monitor tests all the memory, at 0.8 MHz
    INFO(screen_text(machine));
    CHECK(shows(machine, level.banner));
  }
}

TEST_CASE("Triton: a program goes to tape and comes back (local)", "[triton]") {
  TestMachine machine("triton", "l4.1");
  const auto to_monitor = [&] {
    machine.press({"Key Ctrl", "Key C"});
    machine.run(100);
  };
  machine.run(500);
  machine.type("T"); // BASIC
  machine.run(200);
  machine.type("10 PRINT 45-3\n");
  to_monitor();
  machine.type("O");
  machine.run(100);
  machine.press({"Record Tape"});
  machine.type("T\n");
  machine.run(900);
  machine.press({"Stop Tape"});
  machine.type("T");
  machine.run(200);
  machine.type("NEW\nLIST\n");
  machine.run(50);
  CHECK_FALSE(shows(machine, "PRINT 45-3"));
  to_monitor();
  machine.type("I");
  machine.run(100);
  machine.type("T\n");
  machine.press({"Rewind Tape"});
  machine.press({"Play Tape"});
  machine.run(1200);
  INFO(screen_text(machine));
  machine.type("T");
  machine.run(200);
  machine.type("LIST\n");
  machine.run(100);
  INFO(screen_text(machine));
  CHECK(shows(machine, "PRINT 45-3"));
}

TEST_CASE("Triton: 8K BASIC's SAVE and LOAD take a name in brackets (local)", "[triton]") {
  TestMachine machine("triton", "l7.2");
  machine.run(400);
  const auto name = [&](const char* word) { // word ("P")
    machine.type(word);
    machine.type(" ");
    machine.press_shifted("Key Shift", "Key 8");
    machine.press_shifted("Key Shift", "Key 2");
    machine.type("P");
    machine.press_shifted("Key Shift", "Key 2");
    machine.press_shifted("Key Shift", "Key 9");
    machine.type("\n");
  };
  machine.type("J"); // BASIC, which asks where its memory ends
  machine.run(100);
  machine.type("\n");
  machine.run(200);
  machine.type("10 PRINT 45-3\n");
  machine.run(50);
  machine.press({"Record Tape"});
  name("SAVE");
  machine.run(1500);
  machine.press({"Stop Tape"});
  INFO(screen_text(machine));
  machine.type("10 PRINT 7\n");
  machine.run(100);
  machine.press({"Rewind Tape"});
  name("LOAD");
  machine.press({"Play Tape"});
  machine.run(2000);
  INFO(screen_text(machine));
  CHECK(shows(machine, "FILES FOUND"));
  CHECK(shows(machine, "\n42 ")); // a program that has been loaded runs
}

TEST_CASE("Triton: states replay (local)", "[triton]") {
  TestMachine machine("triton", "l7.2");
  machine.run(100);
  cores::testing::check_replay(machine, 200, [](int frame) {
    return frame % 20 < 5 ? std::vector<std::string>{"Key B"} : std::vector<std::string>{};
  });
}

TEST_CASE("Triton: every control exists once (local)", "[triton]") {
  TestMachine machine("triton", "l7.2");
  cores::testing::check_controls(machine);
}

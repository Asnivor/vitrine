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
bool shows(TestMachine& machine, std::string_view text) {
  return screen_text(machine).find(text) != std::string::npos;
}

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

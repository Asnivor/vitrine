// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Scrabble Lexor with its own program, which is local. Our test ROM (tests/roms/mb8841) covers the wiring without.

#include "cores/shared/tests/test_machine.h"

#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine::cores::testing;

// The bars of each place, which have two bytes.
std::vector<int> lit(TestMachine& machine) {
  constexpr int kPlaces = 8;
  std::vector<int> all;
  for (int at = 0; at < kPlaces * 2; ++at) {
    all.push_back(machine.peek(static_cast<std::uint16_t>(at), "Display"));
  }
  return all;
}

} // namespace

TEST_CASE("Scrabble Lexor lights up, and answers its keys", "[mb8841]") {
  TestMachine machine("mb8841", "scrablex");
  machine.run(120);
  const auto first = lit(machine);
  machine.press({"Solo"}, 10, 30);
  machine.press({"Enter"}, 10, 30);
  for (const char* const letter : {"C", "A", "T"}) {
    machine.press({letter}, 10, 20);
  }
  CHECK(lit(machine) != first);
}

TEST_CASE("Scrabble Lexor is the same after going back to a state", "[mb8841][determinism]") {
  TestMachine machine("mb8841", "scrablex");
  check_replay(machine, 400, [](int frame) {
    return frame % 60 < 30 ? std::vector<std::string>{"Solo"} : std::vector<std::string>{"Q"};
  });
}

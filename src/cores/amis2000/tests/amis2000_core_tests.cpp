// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Wildfire with its own program, which is local. Our test ROM (tests/roms/amis2000) covers the wiring without.

#include "cores/shared/tests/test_machine.h"

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace vitrine::cores::testing;

std::vector<int> lit(TestMachine& machine) {
  constexpr int kGrids = 12;
  std::vector<int> all;
  for (int at = 0; at < kGrids * 2; ++at) {
    all.push_back(machine.peek(static_cast<std::uint16_t>(at), "Display"));
  }
  return all;
}

} // namespace

TEST_CASE("Wildfire shoots its ball over the table, and is heard", "[amis2000]") {
  TestMachine machine("amis2000", "wildfire");
  machine.run(60);
  std::set<std::vector<int>> pictures;
  bool heard = false;
  for (int turn = 0; turn < 8; ++turn) {
    machine.press({"Shooter"}, 20, 0);
    for (int frame = 0; frame < 60; ++frame) {
      machine.run(1);
      pictures.insert(lit(machine));
      const auto audio = machine.session().core().audio().samples;
      heard = heard || std::ranges::any_of(audio, [](int value) { return value > 300 || value < -300; });
    }
    machine.press({"Left Flipper", "Right Flipper"}, 10, 10);
  }
  CHECK(pictures.size() > 10);
  CHECK(heard);
}

TEST_CASE("Wildfire is the same after going back to a state", "[amis2000][determinism]") {
  TestMachine machine("amis2000", "wildfire");
  check_replay(machine, 400, [](int frame) {
    return frame % 60 < 30 ? std::vector<std::string>{"Shooter"} : std::vector<std::string>{"Left Flipper"};
  });
}
